'use strict';
const $=s=>document.querySelector(s);
const el=(tag,cls,...children)=>{
  const n=document.createElement(tag);
  if(cls)n.className=cls;
  n.append(...children.filter(x=>x!=null&&x!==false));
  return n;
};
const icons={
  mac:'M3 4h18v13H3z M8 21h8 M12 17v4',
  server:'M3 4h18v6H3z M3 14h18v6H3z M7 7h.1 M7 17h.1 M11 7h6 M11 17h6',
  phone:'M7 2h10q2 0 2 2v16q0 2-2 2H7q-2 0-2-2V4q0-2 2-2z M10 18h4',
  folder:'M3 6V4h7l2 3h9v13H3z M3 10h18',
  arrow:'M4 12h16 M14 6l6 6-6 6',
  shield:'M12 2l8 3v7q0 6-8 10-8-4-8-10V5z M8 12l3 3 5-6',
  terminal:'M3 4h18v16H3z M7 9l3 3-3 3 M13 15h4',
  wifi:'M2 8Q12-1 22 8 M5 12Q12 5 19 12 M9 16Q12 13 15 16 M12 20h.1'
};
function icon(key){
  const svg=document.createElementNS('http://www.w3.org/2000/svg','svg');
  svg.setAttribute('viewBox','0 0 24 24');svg.setAttribute('aria-hidden','true');
  const p=document.createElementNS(svg.namespaceURI,'path');p.setAttribute('d',icons[key]);svg.append(p);return svg;
}
const p=t=>el('p','',t),title=t=>el('h2','',t),strong=t=>el('strong','',t),
  row=(...x)=>el('div','row',...x),card=(...x)=>el('div','card',...x),section=(...x)=>el('section','',...x),
  grow=(...x)=>el('div','grow',...x),hint=t=>el('div','hint',t),
  item=(key,name,detail,...actions)=>el('div','item',icon(key),grow(strong(name),p(detail)),...actions),
  badge=(text,ok)=>el('span','badge '+(ok?'good':'dim'),text),
  field=(name,control)=>el('label','',name,control),
  input=(placeholder,value='')=>Object.assign(el('input'),{placeholder,value,autocomplete:'off',spellcheck:false}),
  option=(text,value)=>Object.assign(el('option','',text),{value}),
  select=(...opts)=>el('select','',...opts),
  button=(text,run,cls='')=>{
    const node=el('button',cls,text);node.type='button';
    node.onclick=()=>task(node,run);
    return node;
  };
function error(e){
  if(e?.name==='AbortError')return;
  const target=$('#error');target.hidden=!e;
  target.textContent=e?e.message||String(e):'';
  if(e)target.scrollIntoView({block:'nearest'});
}
let noteTimer;
function note(text){
  clearTimeout(noteTimer);
  $('#note').textContent=text;$('#note').hidden=false;
  noteTimer=setTimeout(()=>$('#note').hidden=true,3700);
}
async function task(b,func){
  if(b.disabled)return;
  b.disabled=true;error(null);
  try{await func()}catch(e){error(e)}finally{b.disabled=false}
}
function confirmAction(name,desc,label){
  return new Promise(resolve=>{
    const dlg=$('#dialog');
    function end(value){dlg.close();resolve(value)}
    dlg.replaceChildren(title(name),p(desc),row(button('取消',()=>end(false)),button(label,()=>end(true),'danger')));
    dlg.oncancel=()=>resolve(false);dlg.showModal();
  });
}
let key=location.hash.slice(1);
history.replaceState(null,'','/');
let inventory={},env='',tab='overview',selected={},info={},page=0,inviteTimer;
async function api(op,data={}){
  const entering=op==='enter',view=page;
  const res=await fetch(entering?'/enter':'/control',{method:'POST',cache:'no-store',credentials:'omit',
    headers:{'Content-Type':'application/json',Authorization:'Bearer '+key},
    body:JSON.stringify({op,env,...data})});
  const value=await res.json();
  // 切换主机后忽略旧请求，阻止旧页面的下一步操作落在新主机。
  if(!entering&&view!==page)throw new DOMException('已切换工作主机','AbortError');
  if(!res.ok)throw Error(value.error||'请求失败');
  return value;
}
const main=$('#content');
const roles=r=>r===2?'可操作':'只读';
const projectName=id=>id==='0'?'全部普通项目':info.projects?.find(x=>x.project===id)?.name||'原项目已移除';
function hostRow(id,name,desc){
  const b=button('',()=>show(id),id===env?'active':'');
  b.append(icon(id?'server':'mac'),grow(strong(name),el('small','',desc)));
  return b;
}
async function refresh(){
  inventory=await api('list');
  $('#version').textContent=inventory.version;
}
async function show(id=env,section='overview'){
  clearInterval(inviteTimer);error(null);
  const n=++page;
  env=id;tab=section;
  info={};
  selected=inventory.routes?.find(r=>r.env===id)||{};
  if(id&&!selected.env){env='';selected={}}
  const win=inventory.windows?.[env];
  $('#hosts').replaceChildren(hostRow('','本机','当前电脑'),...(inventory.routes||[]).map(r=>hostRow(r.env,r.label,inventory.windows?.[r.env]?.online?'窗口已连接':r.address)));
  const name=env?selected.label:'本机';
  $('#head').replaceChildren(icon(env?'server':'mac'),grow(el('h1','',name),p(env?'SSH · '+selected.address+' · '+selected.platform:'本机项目与会话')),...(env&&win?[badge(win.detail,win.online)]:[]));
  if(env){
    $('#head').append(button(win?'回到工作窗口':'打开工作窗口',async()=>{
      await api('open');note('已请求打开 '+name);
    },'primary'));
  }
  const tabs=[['overview','概览'],['mobile','手机和网页'],['devices','已授权设备']];
  $('#tabs').replaceChildren(...tabs.map(([id,label])=>button(label,()=>show(env,id),tab===id?'active':'')));
  main.replaceChildren(p('正在连接 '+name+'…'));
  if(tab==='folders')return browse('');
  if(env&&tab==='overview'){overview(win);return}
  let result;
  try{result=await api('devices')}catch(e){
    if(n===page)main.replaceChildren(hint('暂时无法读取这台主机的状态。'),button('重试',()=>show(env,tab)));throw e;
  }
  if(n!==page)return;
  info=result;
  if(tab==='overview')overview(win);
  if(tab==='mobile')mobile();
  if(tab==='devices')devices();
}
function overview(win){
  const rows=[];
  if(env){
    rows.push(section(title('远程开发'),card(
      item('folder','打开远端项目','选择主机上的目录，在工作窗口确认信任。',button('选择目录',()=>show(env,'folders'),'primary')),
      item('terminal','模型与命令行','使用这台主机上的 Codex 和 Claude。需要登录时，在远端终端运行对应的 CLI。',button('检查模型',checkAgents),button('检查版本',probeExisting)),
      item('wifi',win?.online?'SSH 已连接':'SSH 连接',win?.last?'上次同步 '+new Date(win.last*1000).toLocaleString():'关闭工作窗口后，任务仍可在这台主机运行。',win?button('断开窗口',async()=>{await api('disconnect');note('已断开窗口，远端任务继续运行');await refresh();await show()}):null,win&&!win.online?button('立即重试',()=>api('retry')):null))));
  }else{
    rows.push(section(title('当前工作主机'),card(
      item('folder',info.projects.length+' 个普通项目',info.busy?'有 '+info.busy+' 项工作正在运行':'当前没有运行中的任务',button('打开工作台',()=>api('local'))),
      item('server','远程开发','通过系统 SSH 连接 Linux 或 Apple Silicon Mac。',button('添加环境',addHost)))));
  }
  rows.push(section(title('远程访问'),card(
    item('phone','手机和网页',env?'为 '+selected.label+' 单独开启手机访问。':info.running?info.origin:'从手机继续查看或接管本机的会话。',button('管理入口',()=>show(env,'mobile'))),
    item('shield','环境身份','更改地址或显示名称时，仍然核对这台主机的指纹。'),
    el('div','mono dim',selected.fingerprint||info.fingerprint))));
  if(env)rows.push(row(
    button('修改名称',()=>{
      const name=input('环境名称',selected.label);
      main.replaceChildren(title('修改环境名称'),field('显示名称',name),row(button('保存',async()=>{await api('rename',{label:name.value});await refresh();await show()},'primary'),button('取消',()=>show())));name.focus()
    }),
    button('停止远端服务',async()=>{
      const x=await api('devices');
      if(x.busy||x.running)throw Error('还有 '+x.busy+' 项工作。请先结束运行中的任务、终端并关闭手机入口。');
      if(await confirmAction('停止 '+selected.label,'当前无运行中的任务。已打开终端的工作区 '+x.terminals+' 个，其他连接 '+x.connections+' 个，已授权设备 '+x.devices.length+' 台。停止后会关闭终端，已打开的窗口将离线。','停止服务')){
        if(win)await api('disconnect');
        await api('stop');note('已停止主机服务');
      }
    }),
    button('移除环境',async()=>{
      if(await confirmAction('移除 '+selected.label,'此电脑上的入口、窗口缓存和草稿将被移除。远端文件与任务保留。','移除')){
        await api('remove');await refresh();await show('');
      }
    },'danger')));
  main.replaceChildren(...rows);
}
function addHost(){
  clearInterval(inviteTimer);page++;error(null);
  $('#tabs').replaceChildren();
  $('#head').replaceChildren(icon('server'),grow(el('h1','','添加 SSH 环境'),p('沿用系统 SSH 配置、密钥代理和跳板机。')));
  const address=input('SSH 别名或 user@host'),port=input('自动'),label=input('例如 开发服务器');
  const choices=el('datalist','',...(inventory.aliases||[]).map(s=>option(s,s)));choices.id='aliases';address.setAttribute('list','aliases');
  port.inputMode='numeric';
  const status=p('第一步只检查系统、版本和可用空间。');
  const probe=button('检查主机',async()=>{
    status.textContent='正在验证 SSH 身份并探测主机…';
    const target={address:address.value.trim(),port:Number(port.value),label:label.value.trim()};
    try{const x=await api('probe',{route:target});renderProbe(x,target)}
    finally{status.textContent='第一步只检查系统、版本和可用空间。'}
  },'primary');
  main.replaceChildren(card(el('div','grid host',field('主机',address),field('端口',port)),choices,field('显示名称（选填）',label),status,row(probe,button('取消',()=>show()))));
  address.onkeydown=e=>{if(e.key==='Enter')probe.click()};address.focus();
}
async function checkAgents(){
  const host=selected.label;
  const n=page;
  const result=await api('agents');
  if(n!==page)return;
  main.replaceChildren(title(host+' 的执行者'),card(...result.items.map(a=>item('terminal',a.name,a.status))),
    hint('需要登录时，在远端终端打开相应的 CLI，按它的提示完成登录后再次检查。'),
    row(button('重新检查',checkAgents),button('返回',()=>show())));
}
async function probeExisting(){
  const target={address:selected.address,port:selected.port||0,label:selected.label,env};
  renderProbe(await api('probe',{route:target}),target);
}
function renderProbe(x,target){
  const reuse=x.compatible;
  const mode=select(option('从本机上传已验签的安装包','upload'),option('在主机上通过 HTTPS 下载','download'));
  const source=input('https://example.com/rcode/releases');
  const link=field('安装包所在目录',source);
  link.hidden=true;link.style.display='none';
  mode.onchange=()=>{link.hidden=mode.value!=='download';link.style.display=link.hidden?'none':''};
  const status=p(reuse?'版本兼容，直接使用。':x.running?'旧后台仍在运行，请完成现有任务再停止。':'校验成功后才切换版本。');
  const run=button(reuse?'连接并选择目录':'安装并连接',async()=>{
    status.textContent='正在准备后台并核对主机身份…';
    const connected=await api('connect',{route:target,mode:reuse?'existing':mode.value,source:source.value.trim()});
    await refresh();await show(connected.env,'folders')
  },'primary');
  run.disabled=!reuse&&(!x.writable||x.running||x.space<x.bytes*4);
  main.replaceChildren(card(
    item('server',x.user+'@'+x.host,x.platform+(x.jump?' · 经 '+x.jump:''),badge('已验证 SSH',true)),
    item('folder',x.directory,'可用空间 '+(x.space/1073741824).toFixed(1)+' GiB'),
    item('terminal','命令行',Object.entries(x.agents).map(([k,v])=>k+'  '+(v==='-'?'未找到':v)).join('　')),
    item('shield',reuse?'已安装 '+x.version:'准备安装 '+x.target,reuse?'保留已有主机数据。':'安装包 '+(x.bytes/1048576).toFixed(1)+' MiB'),
    !reuse?field('安装方式',mode):null,!reuse?link:null,status,row(run,button('返回',()=>show()))));
}
async function browse(path){
  const n=++page;
  const {folder}=await api('folders',{path});
  if(n!==page)return;
  const dir=input('绝对路径',folder.path);
  const go=button('前往',()=>browse(dir.value.trim()));
  dir.onkeydown=e=>{if(e.key==='Enter')go.click()};
  const list=el('div','folders');
  for(const name of folder.children||[]){
    const b=button('',()=>browse((folder.path==='/'?'':folder.path)+'/'+name));
    b.append(icon('folder'),grow(name),icon('arrow'));list.append(b)
  }
  main.replaceChildren(title('在 '+selected.label+' 选择目录'),row(button('上一级',()=>browse(folder.parent)),grow(dir),go),list,hint('将打开 '+folder.path+'。首次添加时请在工作窗口确认信任。'),
    row(button('在 RCode 中打开',async()=>{await api('open',{path:folder.path});note('请在工作窗口确认项目目录')},'primary'),button('返回',()=>show())));
}

function mobile(){
  const host=selected.label||info.label;
  if(!info.running){
    const proxy=Object.assign(el('input'),{type:'checkbox',checked:info.proxy??false});
    const label=input('手机上显示的主机名',host);
    const origin=input('https://mac.example.com',info.origin||'');
    const listen=input('127.0.0.1:8246',info.listen||'127.0.0.1:8246');
    const cert=input('主机上的完整证书链路径'),keyPath=input('主机上的私钥文件路径');
    const tls=el('div','grid',field('TLS 证书',cert),field('私钥路径',keyPath));
    const tip=hint('');
    const change=()=>{
      tls.style.display=proxy.checked?'none':'';
      tip.textContent=proxy.checked?'代理会接触请求内容。请使用自己管理的 HTTPS 代理，原样传递 Host 和 WebSocket 升级头，并设置 X-Forwarded-Proto 为 https。':'请填写这台主机的局域网或专网 IP，证书需受手机信任。只填主机上的文件路径，无需上传私钥。';
      if(proxy.checked)listen.value='127.0.0.1:8246'
    };proxy.onchange=change;change();
    main.replaceChildren(
      section(title('为 '+host+' 开启手机访问'),p('手机会在这台主机上继续当前会话。选择手机能够直接访问的 HTTPS 地址。')),
      card(field('工作主机名',label),field('HTTPS 入口',origin),field('监听地址',listen),
        el('label','choice',proxy,'由本机的 HTTPS 反向代理转发'),tls,tip,
        row(button('开启手机访问',async()=>{
          info=await api('enable',{label:label.value.trim(),origin:origin.value.trim(),listen:listen.value.trim(),proxy:proxy.checked,
            cert:proxy.checked?'':cert.value.trim(),key:proxy.checked?'':keyPath.value.trim()});mobile()
        },'primary'),info.origin?button('恢复原入口',async()=>{await api('resume');note('已请求恢复网关');await show(env,'mobile')}):null))
    );
    return;
  }
  const status=badge('待检测',false);
  const phoneState=badge(info.devices.some(d=>d.connected)?'手机已连通':'等待手机连接',info.devices.some(d=>d.connected));
  const check=button('检查入口',async()=>{
    status.textContent='检查中…';
    try{await api('check');status.textContent='工作主机可访问';status.className='badge good'}
    catch(e){status.textContent='未通过';status.className='badge warn';throw e}
  });
  const health=card(item('wifi',info.origin,info.proxy?'经自有 HTTPS 代理访问':'主机直接提供 HTTPS',check),
    row(badge('主机服务正常',true),status,phoneState));
  const invitation=section();
  const project=select(...info.projects.map(p=>option(p.name+' · '+p.path,p.project)),option('全部普通项目，含今后新增的项目','0'));
  const role=select(option('只读','1'),option('可操作','2'));
  const scope=hint('');
  role.onchange=()=>scope.textContent=role.value==='1'?'可查看授权项目的会话、文件、差异、用量和已有终端输出，以及账号额度。不能输入命令。':'可发送消息、审批、回退或删除会话、查看额度和操作交互终端。可操作设备拥有这台主机用户的命令执行能力。';
  role.onchange();
  function prepare(){
    clearInterval(inviteTimer);
    invitation.replaceChildren(title('配对手机'),card(field('授权范围',project),field('设备权限',role),scope,
       row(button('生成一次性二维码',create,'primary'),p('5 分钟有效，扫码后仍需你确认。'))))
  }
  async function create(){
    const current=page;
    const x=await api('invite',{operate:role.value==='2',project:project.value});
    if(current!==page)return;
    const qr=Object.assign(el('img'),{src:x.qr,alt:'手机配对二维码'});
    const timer=p('');
    const action=section();
    const box=el('div','qr',qr,section(title(host+' · '+roles(x.role)),p(projectName(x.project)),timer,
      row(button('复制一次性链接',async()=>{await navigator.clipboard.writeText(x.link);note('一次性链接已复制')}),button('重新生成',create))));
    invitation.replaceChildren(title('用手机相机扫码'),card(box,action));
    let checking=false,asked=false;
    clearInterval(inviteTimer);
    async function poll(){
      if(checking||page!==current)return;
      const remaining=Math.max(0,Math.ceil(x.expires-Date.now()/1000));
      timer.textContent='剩余 '+Math.floor(remaining/60)+' 分 '+remaining%60+' 秒';
      if(!remaining){clearInterval(inviteTimer);qr.remove();action.replaceChildren(hint('邀请已过期，请重新生成。'));return}
      checking=true;
      try{
        const state=await api('pending');
        if(page!==current)return;
        if(state.status==='expired'){
          clearInterval(inviteTimer);qr.remove();
          await show(env,'devices');note('邀请已结束，请核对设备列表');return
        }
        if(state.status==='pending'&&!asked){
          asked=true;
          phoneState.textContent='手机已连通';phoneState.className='badge good';
          qr.remove();box.style.gridTemplateColumns='1fr';
          const decide=async op=>{
            await api(op,{device:state.device});
            clearInterval(inviteTimer);
            if(op==='reject'){prepare();note('已拒绝此设备');return}
            action.replaceChildren(hint('已批准，等待手机领取会话…'));
            for(let i=0;i<10;i++){
              await new Promise(resolve=>setTimeout(resolve,1200));
              if(page!==current)return;
              const check=await api('pending');
              if(check.status==='expired'){await show(env,'devices');return}
            }
            action.replaceChildren(hint('主机已批准。若网页离开前台，请在手机上重新打开配对页。'),button('查看已授权设备',()=>show(env,'devices')));
          };
          action.replaceChildren(title('核对 '+state.name+' 上的数字'),el('div','code',state.code),p(host+' · '+projectName(state.project)+' · '+roles(state.role)),p('确认两边显示的号码一致后再批准。'),
            row(button('批准 '+roles(state.role),()=>decide('approve'),'primary'),button('拒绝',()=>decide('reject'),'danger')))
        }
      }catch(e){error(e)}finally{checking=false}
    }
    inviteTimer=setInterval(poll,1800);await poll();
  }
  prepare();
  main.replaceChildren(health,invitation,row(button('查看设备',()=>show(env,'devices')),button('关闭手机访问',async()=>{
    if(await confirmAction('关闭 '+host+' 的手机访问','当前网页会断开，所有设备授权将撤销。工作主机上的任务继续运行。','关闭并撤销')){
      await api('disable');await show(env,'mobile');
    }
  },'danger')));
}
function devices(){
  const list=card();
  if(!info.devices.length)list.append(p('还没有授权设备。创建邀请后，手机扫码并经你确认即可加入。'));
  for(const device of info.devices){
    const change=async op=>{
      const wording=op==='read'?'降为只读':'撤销授权';
      if(!await confirmAction(wording,'将断开 '+device.name+' 当前的连接。已启动的任务会继续运行。',wording))return;
      await api(op,{device:device.device});await show(env,'devices')
    };
    list.append(item('phone',device.name+' · '+roles(device.role),projectName(device.project)+' · '+new Date(device.last*1000).toLocaleString(),
      badge(device.connected?'在线':'离线',device.connected),device.role===2?button('降为只读',()=>change('read')):null,
      button('撤销',()=>change('revoke'),'danger')));
  }
  main.replaceChildren(row(grow(title('已授权设备')),button('刷新',()=>show(env,'devices')),button('配对新设备',()=>show(env,'mobile'),'primary')),list,
    hint('只保留最近 30 天内主动使用的设备。已撤销的设备需要重新配对。'));
}
$('#add').onclick=addHost;
(async()=>{
  key=(await api('enter')).token;
  await refresh();
  if(inventory.mode==='add'){await show(inventory.env||'');addHost()}
  else await show(inventory.env||'',inventory.mode==='folders'?'folders':'overview');
})().catch(e=>{main.replaceChildren();error(e)});
