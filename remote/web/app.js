'use strict';
// 页面内存只对应一台主机。持久化公开指纹与待查请求号，草稿和配对秘密不进本地存储。
const $=selector=>document.querySelector(selector);
const el=(tag,cls,...children)=>{
  const n=document.createElement(tag);
  if(cls)n.className=cls;
  n.append(...children.filter(x=>x!=null && x!==false));
  return n;
};
const glyphs={
  back:'M15 5l-7 7 7 7',next:'M9 5l7 7-7 7',plus:'M12 5v14M5 12h14',
  send:'M5 11l7-7 7 7M12 4v16',stop:'M6 6h12v12H6z',
  search:'M18 10a7 7 0 1 1-14 0 7 7 0 0 1 14 0M16 16l5 5',
  thread:'M3 5h18v12H8l-5 4z M7 9h10 M7 13h6',
  folder:'M3 4h7l3 3h8v13H3zM3 10h18',
  download:'M12 3v12m-5-5 5 5 5-5M4 15v5h16v-5',
  file:'M6 3h8l5 5v13H6zM14 3v6h5M10 13h5M10 17h5',
  changes:'M6 4v14M3 6l3-3 3 3M18 20V6M15 18l3 3 3-3',
  terminal:'M3 5h18v14H3zM7 9l3 3-3 3M13 15h4',
  clip:'M9 15l8-8a2 2 0 0 0-3-3L4 14a4 4 0 0 0 6 6L21 9',
  shield:'M12 2l8 3v7q0 6-8 10-8-4-8-10V5z M8 12l3 3 5-6',
  fork:'M8 7v10M8 14c0-5 9-2 9-7M5 4a3 3 0 1 0 6 0 3 3 0 0 0-6 0M5 20a3 3 0 1 0 6 0 3 3 0 0 0-6 0M14 4a3 3 0 1 0 6 0 3 3 0 0 0-6 0',
  quote:'M9 6H4v7h5q0 4-5 5M20 6h-5v7h5q0 4-5 5',
  copy:'M8 8h12v13H8zM4 16V4h11',close:'M6 6l12 12M18 6L6 18',
  camera:'M3 7h4l2-3h6l2 3h4v13H3z M16 13a4 4 0 1 1-8 0 4 4 0 0 1 8 0'
};
function icon(name){
  const svg=document.createElementNS('http://www.w3.org/2000/svg','svg');
  svg.setAttribute('viewBox','0 0 24 24');svg.dataset.name=name;svg.setAttribute('aria-hidden','true');
  const p=document.createElementNS(svg.namespaceURI,'path');p.setAttribute('d',glyphs[name]);svg.append(p);
  return svg;
}
const row=(...nodes)=>el('div','row',...nodes),stack=(...nodes)=>el('div','stack',...nodes),p=t=>el('p','',t),
  title=t=>el('h2','',t),field=(name,node)=>el('label','field',name,node),hint=t=>el('div','hint',t),
  grow=(...nodes)=>el('div','grow',...nodes),blank=t=>el('div','blank',t),span=t=>el('span','ell',t),
  button=(label,run,cls='',symbol='')=>{
    const b=el('button',cls,symbol?icon(symbol):null,label);
    b.type='button';b.onclick=()=>attempt(run);return b;
  },option=(text,value)=>Object.assign(el('option','',text),{value}),
  input=(placeholder,value='')=>Object.assign(el('input'),{placeholder,value,autocomplete:'off',spellcheck:false});
function sheet(label,...children){
  const dlg=$('#sheet');
  delete dlg.dataset.ask;dlg.className='';dlg.setAttribute('aria-label',label);
  const close=button('',closeSheet,'bare icon','close');close.setAttribute('aria-label','关闭');
  dlg.replaceChildren(sheetHandle(dlg),stack(row(title(label),close),...children));
  if(!dlg.open)dlg.showModal();
  dlg.scrollTop=0
}
function closeSheet(){$('#sheet').close()}
function attempt(run){return Promise.resolve().then(run).catch(e=>{notify(e.message||'操作失败')})}
let toastTimer;
const toastNode=$('#toast');
function notify(text,undo){
  const target=toastNode;
  const parent=$('#option-panel').open?$('#option-panel'):$('#sheet').open?$('#sheet'):$('#app');
  if(target)parent.append(target);
  target.textContent=text;target.hidden=false;
  target.classList.toggle('undo',!!undo);
  if(undo)target.append(button('撤销',()=>{target.hidden=true;undo()},'bare'));
  clearTimeout(toastTimer);toastTimer=setTimeout(()=>target.hidden=true,undo?5000:3800)
}
// 同一次断连只计时一次，自动重试不重置延迟，也不在红黄之间来回闪。
const banner=$('#banner'),connectionButton=banner.querySelector('button');
let connectionTimer;
function connectionHint(failed){
  connectionButton.disabled=!failed;
  const label=failed?'连接失败，点击重试':S.session?'正在重新连接电脑':'正在连接电脑';
  if(connectionButton.textContent!==label)connectionButton.textContent=label;
  if(!connectionTimer)connectionTimer=setTimeout(()=>{banner.hidden=false},3000)
}
function clearConnectionHint(){
  clearTimeout(connectionTimer);connectionTimer=null;
  banner.hidden=true
}
function randomID(){
  return Array.from(crypto.getRandomValues(new Uint8Array(16)),b=>b.toString(16).padStart(2,'0')).join('')
}
function storage(type,key,v){
  try{
    if(v===undefined)return window[type].getItem(key);
    if(v==null)window[type].removeItem(key);else window[type].setItem(key,v);
  }catch{}
}
const query=new URLSearchParams(location.search);
let secret=new URLSearchParams(location.hash.slice(1)).get('pair');
history.replaceState(null,'','/'+location.search);
const S={host:null,session:null,online:false,ws:null,projects:new Map(),threads:new Map(),agents:[],models:new Map(),
  current:'',tab:'messages',drafts:new Map(),pending:new Map(),items:new Map(),page:0,total:0,version:0,
  scope:'',attempt:0,synced:0,connectNo:0,route:'pair',sideDraft:false,create:null,workProject:'',turns:[],quotas:new Map()};
const canWrite=()=>S.session?.role===2;
const connected=()=>S.online&&S.ws?.readyState===WebSocket.OPEN;
const current=()=>S.threads.get(S.current);
const project=()=>S.projects.get(S.workProject||S.create?.project||current()?.project);
const root=()=>current()?.root||project()?.root;
const roleName=role=>role===2?'可操作':'只读';
const userAgent=()=>/iPhone/.test(navigator.userAgent)?'我的 iPhone':/Android/.test(navigator.userAgent)?'我的 Android 手机':'我的浏览器';
function panel(name){
  if(S.route!==name&&!toastNode.classList.contains('undo'))toastNode.hidden=true;
  S.route=name;
  armBack();
  $('#app').dataset.page=name;
  for(const key of ['chat','pair','work','usage','preferences'])$('#'+key).hidden=name!==key;
  $('#bar').hidden=name!=='chat'&&name!=='pair';
  $('#logo').hidden=name!=='pair';
  $('#back').hidden=name!=='chat';
  $('#more').hidden=name!=='chat'||!!S.create;
  if(name!=='chat'||S.create)$('#side').hidden=$('#chat-changes').hidden=true;
  $('#new').hidden=!canWrite();$('#new').disabled=!connected();
  $('#role').hidden=!S.session;
  if(S.session)$('#role').textContent=roleName(S.session.role);
  layoutPages()
}
function pairing(...nodes){
  clearConnectionHint();panel('pair');
  const img=Object.assign(el('img'),{src:'/icon.svg',width:50,height:50,alt:'RCode'});
  $('#pair').replaceChildren(el('div','card',img,...nodes))
}

async function request(path,method='GET',data,extra={}){
  const url=path.startsWith('/')?path:'/e/'+S.host.environment+'/v1/'+path;
  const hdr={'X-RCode-Environment':S.host.environment,'X-RCode-Client':'1',...extra};
  let body;
  if(data instanceof Blob)body=data;
  else if(data!==undefined){hdr['Content-Type']='application/json';body=JSON.stringify(data)}
  const ac=new AbortController();
  const timer=setTimeout(()=>ac.abort(),25000);
  try{
    const r=await fetch(url,{method,headers:hdr,body,cache:'no-store',credentials:'same-origin',redirect:'error',signal:ac.signal});
    if(r.ok&&r.headers.get('Content-Type')==='application/octet-stream')return await r.blob();
    const x=await r.json();
    if(!r.ok){const err=Error(x.error||'无法访问主机');err.status=r.status;err.offset=x.offset;throw err}
    return x
  }finally{clearTimeout(timer)}
}
async function environment(){
  const res=await fetch('/.well-known/rcode/environment',{credentials:'omit',cache:'no-store',redirect:'error',signal:AbortSignal.timeout(12000)});
  if(!res.ok)throw Error('这个地址没有提供 RCode 服务');
  const h=await res.json();
  if(h.protocol!==1||!/^[a-f0-9]{32}$/.test(h.environment)||!/^[a-f0-9]{64}$/.test(h.fingerprint))throw Error('网页版本或主机响应不匹配，请刷新页面');
  const saved=storage('localStorage','rcode.identity');
  const id=h.environment+'.'+h.fingerprint;
  if((S.host&&S.host.environment+'.'+S.host.fingerprint!==id)||(query.has('env')&&(h.environment!==query.get('env')||h.fingerprint!==query.get('fp')))||saved&&saved!==id){
    const err=Error('当前地址指向了另一台工作主机。请核对地址和指纹，改用独立域名。');err.identity=true;throw err
  }
  S.host=h;$('#host').disabled=false;
}
async function pair(){
  const name=input('例如 我的 iPhone',userAgent());name.maxLength=42;
  const apply=button('申请配对',async()=>{
    if(!name.value.trim())throw Error('请填写设备名称');
    apply.disabled=true;
    try{
      const claim=await request('/v1/pair/claim','POST',{secret,name:name.value.trim()});
      secret=null;
      pairing(title('在主机上核对号码'),p(S.host.label+' · '+roleName(claim.role)),p(claim.allProjects?'全部普通项目，含今后新增的项目':'仅限主机选定的项目'),el('div','code',claim.code),
        p('请在 RCode 的「手机和网页」页批准这台设备。核对码不能用于登录。'));
      let delay=1200;
      while(Date.now()/1000<claim.expires+2){
        await new Promise(resolve=>setTimeout(resolve,delay));
        try{
          const response=await request('/v1/pair/complete','POST',{ticket:claim.ticket});
          if(response.status==='paired'){await connect();return}
        }catch(e){if(e.status&&e.status<500)throw e;delay=3000}
      }
      throw Error('配对邀请已过期，请重新扫码')
    }catch(e){pairError(e)}
  },'primary');
  pairing(title('连接到 '+S.host.label),hint('请核对这是你要访问的工作主机。'),field('设备名称',name),p('主机指纹'),el('div','mono',S.host.fingerprint),
    S.host.proxy?p('此入口经过主机持有人配置的 HTTPS 反向代理。'):null,apply)
}
function pairError(e){
  pairing(title('无法完成配对'),p(e.message),button('重新检查',()=>connect(),'primary'))
}
function forget(){
  backgrounds.release();
  closeOptions();
  releaseNavigation();releaseVisuals();clearTimeout(toastTimer);toastNode.hidden=true;toastNode.textContent='';
  document.title='RCode';
  if(S.ws){S.ws.onclose=null;S.ws.close()}
  S.connectNo++;S.online=false;S.ws=null;S.session=null;
  endWorkspace();closeSheet();clearConnectionHint();
  if(S.scope)storage('sessionStorage',pendingKey(),null);
  for(const d of S.drafts.values()){d.files.forEach(releaseFile);d.saved?.files.forEach(releaseFile)}
  $('#quote-selection')?.remove();
  clearUsage();
  for(const name of ['projects','threads','models','items','drafts','pending'])S[name].clear();
  S.create=null;S.pulled=false;
  S.current='';S.agents=[];S.scope='';S.workProject='';S.turns=[];
  for(const id of ['list','messages','ask','quoted','topic','attachments','workspace','filter','nav','sheet'])$('#'+id).replaceChildren();
  $('#draft').value='';$('#search').value='';
}
function unpaired(){
  forget();
  pairing(title('从工作主机扫码加入'),p('在 RCode 打开「环境与远程访问 → 手机和网页」，生成一次性二维码。'),
    hint('主屏幕应用若未共享浏览器的登录状态，可粘贴新邀请在这里配对。'),
    button('使用一次性链接',pasteInvite,'primary'),button('检查已有授权',()=>connect()))
}
function pasteInvite(){
  const link=input('粘贴完整的邀请链接');
  link.type='password';link.autocomplete='off';
  sheet('在当前设备配对',hint('请使用 '+S.host.label+' 生成的新邀请。'),field('一次性链接',link),
    button('核对工作主机',async()=>{
      let url;
      try{url=new URL(link.value.trim())}catch{throw Error('请粘贴完整的邀请链接')}
      const token=new URLSearchParams(url.hash.slice(1)).get('pair');
      if(url.origin!==location.origin||url.pathname!=='/'||url.username||url.password||
         url.searchParams.get('env')!==S.host.environment||url.searchParams.get('fp')!==S.host.fingerprint)
        throw Error('邀请属于其他工作主机，请检查入口');
      if(!/^[a-f0-9]{64}$/.test(token))throw Error('邀请信息不完整');
      link.value='';closeSheet();secret=token;await connect()
    },'primary'))
}

function write(v){
  if(!connected()){notify('主机离线，操作没有发出');return false}
  S.ws.send(JSON.stringify(v));return true
}
function updateOnline(on){
  S.online=on;
  if(S.route==='preferences'&&['chat','translation','list','environment'].includes(prefsPage))refreshPreferences();
  $('#new').disabled=!on;
  if(on){
    S.attempt=0;S.synced=Date.now();clearConnectionHint()
  }else{
    closeOptions();
    document.querySelectorAll('#ask button,#sheet button.primary').forEach(b=>b.disabled=true);
    termOffline()
  }
  if(S.current||S.create)composer();
  liveStatus()
}
let reconnectTimer,heartbeat,lastFrame=0;
function retry(){
  clearTimeout(reconnectTimer);clearInterval(heartbeat);
  connectionHint(!S.online||!navigator.onLine);
  if(S.session)updateOnline(false);
  const delay=Math.min(15000,500*Math.pow(2,S.attempt++))*(.85+Math.random()*.3);
  reconnectTimer=setTimeout(()=>connect(true),delay)
}
async function connect(automatic=false){
  if(!automatic)connectionHint(!navigator.onLine);
  const generation=++S.connectNo;
  clearTimeout(reconnectTimer);clearInterval(heartbeat);
  if(S.ws){S.ws.onclose=null;S.ws.close();S.ws=null}
  if(S.session)updateOnline(false);
  try{
    await environment();
    if(generation!==S.connectNo)return;
    if(secret){await pair();return}
    const session=await request('session');
    if(generation!==S.connectNo)return;
    if(session.environment!==S.host.environment||session.fingerprint!==S.host.fingerprint)throw Object.assign(Error('主机身份已更改'),{identity:true});
    const scope=session.environment+'.'+session.device+'.'+session.revision;
    if(S.scope&&S.scope!==scope){
      forget();
      pairing(title('设备权限已变更'),p('请重新载入最新授权。'),button('重新连接',connect,'primary'));return
    }
    S.scope=scope;S.session=session;loadPreferences();
    storage('localStorage','rcode.identity',session.environment+'.'+session.fingerprint);
    const socket=new WebSocket('wss://'+location.host+'/e/'+session.environment+'/v1/stream','rcode.v1');
    S.ws=socket;lastFrame=Date.now();
    let hello=false;
    heartbeat=setInterval(()=>{
      if(Date.now()-lastFrame>48000){socket.close();return}
      if(socket.readyState===WebSocket.OPEN)socket.send(JSON.stringify({op:'ping'}))
    },18000);
    socket.onclose=()=>{if(socket===S.ws)retry()};
    socket.onmessage=e=>{
      if(socket!==S.ws)return;
      lastFrame=Date.now();
      if(S.online)S.synced=lastFrame;
      const v=JSON.parse(e.data);
      if(!hello){
        if(v.op!=='hello'||v.environment!==session.environment||v.device!==session.device||v.revision!==session.revision||v.fingerprint!==session.fingerprint){
          socket.close();return
        }
        hello=true;S.threads.clear();S.projects.clear();S.models.clear();S.items.clear();S.agents=[];S.session=v;
        return
      }
      if(v.op==='ready'){
        updateOnline(true);restorePending();
        restorePage();
        if(S.pulled){S.pulled=false;notify('上次同步 · 刚刚')}
        loadQuotas();
        for(const id of S.pending.keys())write({op:'status',id});
        resumeFiles();
        return
      }
      eventFromHost(v)
    };
  }catch(e){
    if(generation!==S.connectNo)return;
    if(e.status===401){unpaired();return}
    if(e.identity||e.status===409){forget();pairError(e);return}
    retry()
  }
}

const connectionMode=()=>location.hostname.endsWith('.ts.net')?'Tailscale · HTTPS':S.host.proxy?'HTTPS 代理':'HTTPS 直连';
function hostActions(){
  return [button('重新连接',()=>{closeSheet();connect()}),button('退出此设备',async()=>{
    if(hasDraft()&&!confirm('退出会清除本页未发送的草稿。确认退出吗？'))return;
    await request('session','DELETE');unpaired()
  },'danger')]
}
function hostDetails(){
  if(!S.host)return;
  const nodes=[row(icon('host'),grow(S.host.label),el('span',connected()?'good':'warn',connected()?'已连接':'正在重连')),
    p(location.origin),p('上次同步 · '+(S.synced?formatTime(S.synced/1000):'尚未同步')),
    el('details','',el('summary','','身份指纹 · '+S.host.fingerprint.slice(0,8)),el('div','mono',S.host.fingerprint),p('环境编号'),el('div','mono',S.host.environment))];
  if(project())nodes.push(p('当前工作目录'),el('div','mono',project().path));
  if(S.session){
    const platform=({darwin:'macOS',linux:'Linux'})[S.session.platform]||S.session.platform;
    const mode=connectionMode();
    nodes.push(row(el('span','chip',roleName(S.session.role)),p([platform,mode,S.host.version].filter(Boolean).join(' · '))));
    nodes.push(...hostActions())
  }
  sheet('连接详情',...nodes)
}
function size(){
  const viewport=window.visualViewport;
  if(viewport&&viewport.scale>1.01)return;
  const height=Math.floor(viewport?.height||innerHeight),html=document.documentElement;
  const keep=S.current&&S.tab==='messages'&&S.route==='chat'&&atBottom();
  html.style.setProperty('--vh',height+'px');
  html.style.setProperty('--viewport-y',Math.max(0,Math.floor(viewport?.offsetTop||0))+'px');
  html.classList.toggle('keyboard',height<innerHeight-110);
  html.classList.toggle('short-view',height<510);
  if(S.tab==='term')fitTerm();
  if(activeDiff)fitDiffGesture();
  if(S.current||S.create)sizeDraft();
  if(keep)view.scrollTop=view.scrollHeight
}
function hasDraft(){
  return !!S.create?.text||!!S.create?.files?.length||[...S.drafts.values()].some(d=>d.saved||d.text||d.files.length||d.refs.length)||S.pending.size>0
}
function start(){
  connectionButton.onclick=()=>connect();
  $('#host').onclick=()=>{
    if(S.sideDraft||current()?.side)return sideMenu(S.sideDraft?current():S.threads.get(current().source));
    if(current())threadInfo(current());
    else if(S.create&&!S.fixedProject)projectPicker(S.create.project,switchProject);
    else hostDetails()
  };
  for(const [id,symbol] of Object.entries({back:'back',new:'edit',attach:'plus',send:'send',stop:'stop',more:'more','work-back':'back'}))$('#'+id).append(icon(symbol));
  $('#searchBox').prepend(icon('search'));
  bindNavigation();bindMobile();applyAppearance();
  $('#filter').onchange=searchThreads;$('#search').oninput=searchThreads;$('#new').onclick=()=>createThread();
  $('#sheet').onclose=()=>{
    if($('#sheet').open)return;
    $('#app').append(toastNode);$('#sheet').replaceChildren()
  };
  bindChat();bindFiles();size();
  window.visualViewport?.addEventListener('resize',size);
  window.visualViewport?.addEventListener('scroll',size);
  window.addEventListener('resize',size);
  window.addEventListener('beforeunload',e=>{if(hasDraft()){e.preventDefault();e.returnValue=''}});
  window.addEventListener('online',()=>{if(S.session||connectionTimer)connect()});
  window.addEventListener('offline',()=>{
    if(S.session||connectionTimer)connectionHint(true);
    if(S.session){updateOnline(false);S.ws?.close()}
  });
  document.addEventListener('visibilitychange',()=>{
    if(document.hidden&&term&&connected()){
      write({op:'term.detach',root:term.root,slot:term.slot,generation:term.generation});
      termOffline()
    }else if(!document.hidden&&S.session)connect()
  });
  window.addEventListener('pageshow',e=>{if(e.persisted&&S.session)connect()});
  let lastActivity=0;
  for(const name of ['pointerdown','keydown','touchstart'])document.addEventListener(name,e=>{
    if(e.isTrusted&&connected()&&Date.now()-lastActivity>60000){
      lastActivity=Date.now();request('activity','POST',{}).catch(()=>{})
    }
  },{passive:true});
  connect()
}
window.addEventListener('DOMContentLoaded',start);
