'use strict';
function fontSizes(min,max){
  return Object.fromEntries(Array.from({length:max-min+1},(_,i)=>[min+i,(min+i)+' px']))
}
const monoSizes=fontSizes(9,24);
const palettes={
  blue:['默认','#fcfcfc','#000000','#3756e8','#8b9cf6'],
  rose:['桃霞','#fff7fa','#1c0f17','#be365b','#ef82af'],
  green:['松青','#f5f8f4','#0b1816','#147653','#6dd6ac'],
  teal:['晴海','#f3f9fc','#08171f','#146b9c','#6ed1e3'],
  orange:['琥珀','#fff8ef','#1b120e','#af511d','#fbb36f'],
  violet:['紫藤','#f9f6fe','#140f20','#7953bf','#bc9bef'],
  indigo:['星夜','#f6f7ff','#0d1025','#4c50cb','#a2a8ff']
};
const paletteNames=Object.fromEntries(Object.entries(palettes).map(([id,[name]])=>[id,name]));
const wallPresets={off:100,soft:78,normal:57,vivid:28};
// 仅保存设置偏好。会话正文、草稿、配对凭据、主机文件和终端内容不写入本地存储。
const prefDefs={
  theme:['外观模式','system',{system:'跟随系统',light:'浅色',dark:'深色'}],
  wallpaper:['背景图片',wallPresets.normal,null,'壁纸 更换图片 自定义背景 背景透明度'],
  accent:['主题','blue',paletteNames],
  accentDark:['深色主题','blue',paletteNames],
  uiSize:['界面字号','14',fontSizes(11,17)],
  font:['消息字号','14',fontSizes(11,20)],
  codeSize:['代码字号','13',monoSizes],
  termFont:['终端字号','13',monoSizes],
  density:['列表密度','normal',{compact:'紧凑',normal:'标准',large:'宽松'}],
  motion:['界面动画',true],
  solid:['降低透明度',false],
  group:['会话分组','project',{project:'按项目',recent:'最近会话'}],
  sort:['会话排序','recent',{recent:'最近活动',created:'创建时间',name:'名称'}],
  time:['时间格式','relative',{relative:'相对时间',exact:'日期时间',none:'隐藏'}],
  rows:['会话显示方式','detail',{detail:'详细',compact:'单行'}],
  working:['运行中会话单独分组',true],
  navGit:['顶栏显示文件改动数',true],navRunning:['显示运行中任务栏',true],
  inApp:['应用内通知',false,null,'在本页提示其他会话的动态。'],
  alerts:['系统通知',false,null,'网页在后台时接收提醒。'],
  notifyDone:['任务完成通知',true],notifyFailed:['任务失败通知',true],notifyWaiting:['待处理请求通知',true],
  confirmArchive:['归档前确认',false],
  preview:['Markdown 输入预览',false,null,'在输入框上方预览草稿排版。'],
  followup:['追加消息方式','queue',{queue:'排队',steer:'插话'},'与主机同步。长按发送键切换，不支持插话时排队。'],
  scaleImages:['缩小图片附件',false,null,'发送前将大图长边缩至 2,000 像素。关闭后发送原图。'],
  readAloud:['显示朗读按钮',false,null,'用浏览器语音朗读回复。'],
  width:['聊天宽度','comfortable',{slim:'紧凑',comfortable:'舒适',wide:'宽屏'}],
  diffColors:['差异颜色','green',{green:'红色和绿色',blue:'橙色和蓝色'}],
  hideWhitespace:['忽略空白字符改动',false],
  enter:['回车键行为','line',{line:'换行',send:'发送'}],
  tools:['工具调用记录','all',{all:'全部',failed:'仅异常',none:'隐藏'},'运行中的调用和子 Agent 始终显示。'],
  replyLanguage:['回复译文语言','',{'':'跟随界面'}],
  translateSend:['发送前自动翻译',false,null,'主机翻译模型接收原文，Agent 接收译文。'],
  sendLanguage:['发送译文语言','en-US',{'en-US':'English'}],
  agent:['新会话默认模型','',{}],
  voice:['显示语音输入按钮',false,null,'浏览器转写后填入草稿。'],
  language:['语音识别语言','auto',{auto:'跟随浏览器','zh-CN':'普通话','zh-HK':'粤语','en-US':'英语','ja-JP':'日语','ko-KR':'韩语'}],
  wrap:['文件自动换行',false],
  codeWrap:['代码块自动换行',false],
  diffWrap:['差异视图自动换行',false],
  diffMode:['差异视图','unified',{unified:'单栏',split:'并排'}],
  termBlink:['终端光标闪烁',true],
  termKeys:['显示终端按键栏',true],
  // 无标签的项只兼容旧偏好，沿用原校验，保存时只保留自定义值。
  agentIcons:[null,true],confirmUnpin:[null,false],detailMode:[null,'chat',{chat:true,stay:true}],
  navPending:[null,true],titleStatus:[null,true],follow:[null,true],markdown:[null,true],numbers:[null,true],
  typeface:[null,'system',{system:true,sans:true,serif:true}],
  termScroll:[null,'3500',{1000:true,3500:true,10000:true}]
};
// 分区仅用于排列入口，每个入口都直接显示设置内容。
const prefGroups=[
  ['偏好',[
    ['appearance','外观','palette',['theme','accent','wallpaper','uiSize','font','codeSize','termFont','width','motion','solid']],
    ['notifications','通知','bell',['notifyDone','notifyFailed','notifyWaiting','alerts','inApp']]
  ]],
  ['会话',[
    ['chat','聊天','message-square',['enter','preview','scaleImages','followup','codeWrap','tools']],
    ['list','会话列表','list',['group','sort','time','density','rows','working','navGit','navRunning','confirmArchive']],
    ['translation','消息翻译','translate',['replyLanguage','translateSend','sendLanguage'],'与主机同步'],
    ['voice','语音输入','mic',['voice','language','readAloud']]
  ]],
  ['智能体',[
    ['providers','模型与账号','sparkles',['agent'],'主机上的账号']
  ]],
  ['开发',[
    ['dev','文件','folder',['wrap']],
    ['diff','差异与改动','file-diff',['diffMode','hideWhitespace','diffColors','diffWrap']],
    ['terminal','终端','square-terminal',['termBlink','termKeys']]
  ]],
  ['系统',[
    ['environment','环境与权限','shield',[],'设备 访问权限 授权项目 连接 主机 指纹 退出'],
    ['about','关于与诊断','info',[],'版本 同步 诊断']
  ]]
];
const prefPages=prefGroups.flatMap(([,pages])=>pages);
const prefSections={
  notifyDone:'通知事件',alerts:'通知方式',navGit:'状态提示',group:'分组与排序',time:'列表显示',confirmArchive:'操作确认',
  theme:'外观模式',wallpaper:'背景图片',accent:'主题',uiSize:'字体排版',width:'界面',enter:'输入框',followup:'消息与工具',
  replyLanguage:'翻译语言',diffMode:'文件差异',voice:'语音识别',readAloud:'朗读',agent:'新会话',termBlink:'终端显示',wrap:'文件预览'
};
const sharedOps={group:'threadGroup',sort:'threadSort',followup:'followUp',replyLanguage:'replyLanguage',translateSend:'translateSend',sendLanguage:'sendLanguage'};
let sharedHost=null;
function receivePreferences(v){
  prefs.followup=v.followUp;S.language=v.language;
  const shared=v.shared;
  if(shared){
    sharedHost=shared;
    prefDefs.replyLanguage[2]={'':'跟随界面',...shared.languages};
    prefDefs.sendLanguage[2]=shared.languages;
    for(const key of Object.keys(sharedOps))if(Object.hasOwn(shared,key))prefs[key]=shared[key]
  }
  if(listVisible())renderList();
  if(S.route==='preferences'&&(['chat','list','translation'].includes(prefsPage)||$('#preferences input[type=search]')?.value))refreshPreferences();
  if(S.current)composer()
}
function refreshPreferences(){
  const box=$('#preferences .pref-body');
  if(!box)return;
  const top=box.scrollTop;
  renderSettings($('#preferences input[type=search]')?.value||'');
  box.scrollTop=top
}
const defaults=()=>Object.fromEntries(Object.entries(prefDefs).map(([key,v])=>[key,v[1]]));
let prefs=defaults(),prefsPage='';
const prefKey=()=>'rcode.mobile.v1.'+S.session.environment+'.'+S.session.device;
function loadPreferences(){
  prefs=defaults();sharedHost=null;readThemes();
  let saved;
  try{saved=JSON.parse(storage('localStorage',prefKey()))}catch{}
  // 旧版的工具开关和系统通知升级后保留原有选择。
  if(typeof saved?.tools==='boolean')saved.tools=saved.tools?'all':'failed';
  if(typeof saved?.wallpaper==='string')saved.wallpaper=wallPresets[saved.wallpaper];
  if(saved&&(!Number.isInteger(saved.wallpaper)||saved.wallpaper<0||saved.wallpaper>100))delete saved.wallpaper;
  if(typeof saved?.alerts==='string'){
    const old=saved.alerts;
    saved.alerts=old!=='off';
    saved.notifyDone=saved.notifyFailed=old!=='attention';
    saved.notifyWaiting=true
  }
  for(const [key,[,value,options]] of Object.entries(prefDefs)){
    // 旧版只存一套配色。沿用 accent 作为浅色，未单独设置深色时继承旧值。
    const x=key==='accentDark'?(saved?.accentDark??saved?.accent):saved?.[key];
    if(typeof x===typeof value&&(!options||Object.hasOwn(options,x)||options===paletteNames&&Object.hasOwn(ownThemes,x)||key==='agent'&&x.length<=160))prefs[key]=x
  }
  backgrounds.load();
  applyAppearance()
}
function applyAppearance(){
  const root=document.documentElement;
  root.dataset.theme=prefs.theme==='system'?(appearanceQuery.matches?'dark':'light'):prefs.theme;
  root.dataset.density=prefs.density;
  root.dataset.font=prefs.typeface;root.dataset.width=prefs.width;root.dataset.diff=prefs.diffColors;
  applyPalette();
  backgrounds.apply();
  root.classList.toggle('reduce',!prefs.motion);root.classList.toggle('solid',prefs.solid);
  root.classList.toggle('wrap-code',prefs.codeWrap);
  root.classList.toggle('wrap-file',prefs.wrap);
  root.classList.toggle('wrap-diff',prefs.diffWrap);
  root.classList.toggle('line-numbers',prefs.numbers);
  root.style.setProperty('--ui-size',prefs.uiSize+'px');
  root.style.setProperty('--text-size',prefs.font+'px');
  root.style.setProperty('--code-size',prefs.codeSize+'px');
  document.querySelector('meta[name=theme-color]').content=getComputedStyle(root).getPropertyValue('--bg').trim();
  for(const r of visualRows.values())r.render?.theme(visualTheme());
  if(term){
    term.x.options.fontSize=Number(prefs.termFont);term.x.options.cursorBlink=prefs.termBlink;
    term.x.options.scrollback=Number(prefs.termScroll);fitTerm()
  }
  space.querySelector('.keys')?.toggleAttribute('hidden',!prefs.termKeys||!canWrite())
}
function savePreference(key,value){
  if(sharedOps[key]){
    if(!canWrite()||!dispatch({op:sharedOps[key],thread:'0',choice:String(value)}))refreshPreferences();
    return
  }
  prefs[key]=value;
  const local=Object.entries(prefs).filter(([k,v])=>!sharedOps[k]&&(prefDefs[k][0]||v!==prefDefs[k][1]));
  storage('localStorage',prefKey(),JSON.stringify(Object.fromEntries(local)));
  if(key==='wallpaper'){backgrounds.apply();return}
  applyAppearance();
  if(listVisible())renderList();else badges();
  if(current()){
    composer();renderTopic();
    if(key==='tools')showHistory();
    if(['diffMode','hideWhitespace'].includes(key)&&S.tab==='changes'&&$('#diff'))refreshDiff();
    renderDraftPreview()
  }
  if(!prefs.voice)stopSpeech();
  if(S.route==='preferences'&&['inApp','alerts'].includes(key))refreshPreferences()
}
function preference(key){
  const [label,,choices,description]=prefDefs[key];
  const name=el('div','pref-name',label);
  if(description)name.append(p(description));
  const line=el('label','pref-row',name);
  let control;
  if(choices){
    control=el('select');
    const options=Object.entries(choices);
    control.append(...options.map(([value,name])=>option(name,value)));
    control.value=options.some(([value])=>value===prefs[key])?prefs[key]:options[0][0];
    control.onchange=()=>savePreference(key,control.value)
  }else{
    control=Object.assign(el('input','switch'),{type:'checkbox',checked:prefs[key]});
    control.setAttribute('role','switch');
    control.onchange=async()=>{
      if(key==='alerts'&&control.checked){
        try{if(await Notification.requestPermission()!=='granted')throw Error()}
        catch{control.checked=false;notify('系统通知未获授权，可改用应用内通知');return}
      }
      if(S.session)savePreference(key,control.checked)
    }
  }
  control.setAttribute('aria-label',label);
  if(sharedOps[key]){
    control.disabled=!canWrite()||!connected()||(!sharedHost&&key!=='followup');
    if(key==='group'||key==='sort')name.append(p('与工作主机同步'));
    if(!canWrite())name.append(p('此设备只读'))
  }
  if(key==='sendLanguage'&&!prefs.translateSend)control.disabled=true;
  if(key==='voice'||key==='language')control.disabled=!speechAPI||!canWrite();
  if(key==='alerts'&&!window.Notification){control.disabled=true;name.append(p('此浏览器不支持系统通知。'))}
  if(key==='readAloud')control.disabled=!window.speechSynthesis;
  line.append(control);
  return line
}
let settingsScroll=0;
function settingsBack(){
  if(S.prefBack?.direct){returnFromSettings();return}
  const top=settingsScroll;
  openSettings();
  $('#preferences .pref-body').scrollTop=top
}
function openSettings(page=''){
  if(!S.session)return;
  if(S.route!=='preferences'){
    const back=S.current||S.workProject?{thread:S.current,project:S.workProject,tab:S.tab,turn:S.workTurn,direct:!!page}:null;
    leavePage();S.prefBack=back;settingsScroll=0
  }else if(!prefsPage&&page)settingsScroll=$('#preferences .pref-body')?.scrollTop||0;
  if(!page&&S.prefBack)S.prefBack.direct=false;
  prefsPage=page;panel('preferences');
  const modal=$('#preferences'),body=el('div','pref-body scroll');
  const search=input('搜索设置');search.type='search';search.setAttribute('aria-label','搜索设置');
  search.oninput=()=>renderSettings(search.value);
  const label=prefPages.find(x=>x[0]===page)?.[1]||'设置';
  const origin=S.prefBack?.tab==='messages'?'返回对话':'返回工作区';
  const back=page||S.prefBack?actionIcon(page&&!S.prefBack?.direct?'返回设置':origin,'back',page?settingsBack:returnFromSettings,'glass'):null;
  modal.replaceChildren(el('header','page-head',back,el('h1','',label)),...page?[]:[el('label','search',icon('search'),search)],body);
  shrinkOnScroll(body);renderSettings()
}
function returnFromSettings(){
  const back=S.prefBack;
  if(back?.project&&!back.thread){openWorkspace(back.project,back.tab);return}
  if(!back||!S.threads.has(back.thread)){home();return}
  openChat(back.thread);
  if(back.tab!=='messages')goTab(back.tab,false,back.turn)
}
function renderSettings(q=''){
  const box=$('#preferences .pref-body');if(!box)return;
  q=q.trim().toLowerCase();
  box.replaceChildren();box.scrollTop=0;
  box.classList.toggle('pref-index',!prefsPage&&!q);
  if(!prefsPage&&!q){
    for(const [heading,pages] of prefGroups){
      const items=pages.map(([id,label,glyph])=>{
        const b=menuItem(label,'',()=>openSettings(id));
        b.prepend(glyph==='list'||glyph==='translate'?icon(glyph):pickerIcon('pref-'+glyph));
        b.dataset.key=id;b.append(icon('next'));return b
      });
      box.append(el('h2','',heading),el('div','pref-group',...items))
    }
    return
  }
  for(const [heading,pages] of prefGroups)for(const [id,label,,keys,keywords=''] of pages){
    if(!q&&id!==prefsPage)continue;
    const hit=!q||[heading,label,keywords].some(word=>word.toLowerCase().includes(q));
    let sectionName='';
    const selected=keys.filter(key=>{
      if(prefSections[key])sectionName=prefSections[key];
      if(key==='accent'&&!hit&&Object.values({...palettes,...ownThemes}).some(([name])=>name.toLowerCase().includes(q)))return true;
      return hit||[prefDefs[key][0],prefDefs[key][3],sectionName].join(' ').toLowerCase().includes(q)
    });
    if(!hit&&!selected.length)continue;
    let group;
    const section=name=>{
      group=el('div','pref-group');
      box.append(el('h2','',name),group)
    };
    for(const key of selected){
      if(!group||prefSections[key])section(q&&prefSections[key]?label+' · '+prefSections[key]:prefSections[key]||label);
      if(key==='agent')group.append(defaultSettings())
      else if(key==='theme')group.append(schemeSettings());
      else if(key==='wallpaper')group.append(backgrounds.settings());
      else if(key==='accent')group.append(themeSettings(hit||prefDefs.accent[0].includes(q)?'':q));
      else group.append(preference(key))
    }
    if(!group)section(id==='environment'?'工作主机':id==='about'?'应用信息':label);
    if(!hit)continue;
    const detail=(key,value)=>group.append(el('div','pref-row',grow(key),el('small','pref-value',String(value))));
    if(id==='notifications'&&!prefs.alerts&&!prefs.inApp)box.append(p('请开启至少一种通知方式，才能收到提醒。'));
    if(id==='translation')box.append(p('翻译语言与主机同步。翻译账号、模型和思考强度由主机设置。'));
    if(id==='providers'){
      section('主机上的账号');
      for(const a of S.agents)group.append(el('div','pref-row',providerMark(a.id),grow(a.name),el('small',a.available?'good':'muted',a.available?'可用':'不可用')));
      box.append(p('在主机上管理账号和模型，在手机对话中切换模型。'))
    }
    if(id==='environment'){
      detail('主机名称',S.host.label);detail('连接状态',connected()?'已连接':'离线');
      detail('连接方式',connectionMode());detail('连接地址',location.origin);
      detail('身份指纹',S.host.fingerprint);detail('环境编号',S.host.environment);
      if(project())detail('当前工作目录',project().path);
      section('访问权限');
      detail('设备信息',userAgent());
      detail('设备权限',roleName(S.session.role));detail('授权项目',S.projects.size+' 个');
      for(const t of S.projects.values())detail(t.title,t.path);
      box.append(p(canWrite()?'可操作会话（含回退和删除）、审批请求、上传附件、查看用量和额度、接管终端。':S.session.terminalView?'可查看会话、审批、文件、改动、用量、额度和已有终端输出。':'可查看会话、审批、文件、改动、用量和额度。'));
      box.append(p('在主机上更改设备权限。'));
      section('连接操作');
      group.append(el('div','host-actions',...hostActions()))
    }
    if(id==='voice'&&!speechAPI)box.append(p('此浏览器不支持语音输入，可用键盘听写。'));
    if(id==='about'){
      detail('RCode',S.host.version);section('诊断');detail('会话数量',S.threads.size);
      detail('上次同步',S.synced?new Date(S.synced).toLocaleTimeString():'尚未同步');
      detail('待确认请求',S.pending.size);detail('页面尺寸',innerWidth+' × '+innerHeight);
    }
  }
  if(!box.childElementCount)box.append(blank('没有匹配的设置'))
}

Object.assign(glyphs,{
  palette:'M21 11a9 9 0 1 0-9 10h1c3 0 2-2 1-3.5S14 15 16 15h2c2 0 3-1.5 3-4M7 9h.3m3-3h.3m4 1h.3m2 3h.3',
  moon:'M21 13a9 9 0 1 1-10-10 8 8 0 0 0 10 10Z',
  speaker:'M3 9h4l5-4v14l-5-4H3zM16 8q4 4 0 8M19 5q7 7 0 14'
});
const paletteKey=()=>prefKey()+'.themes';
let ownThemes={};
function readThemes(){
  ownThemes={};
  try{
    const data=JSON.parse(storage('localStorage',paletteKey()));
    for(const [id,values] of Object.entries(data))if(/^local-[0-9a-f]{8}$/.test(id)&&validTheme(values))ownThemes[id]=values
  }catch{}
}
function validTheme(x){
  return Array.isArray(x)&&x.length===5&&typeof x[0]==='string'&&x[0].trim().length>0&&x[0].length<40&&
    x.slice(1).every(c=>typeof c==='string'&&/^#[a-f0-9]{6}$/i.test(c))
}
function applyPalette(){
  const root=document.documentElement,dark=root.dataset.theme==='dark';
  const key=dark?prefs.accentDark:prefs.accent;
  root.dataset.accent=key;
  const palette=ownThemes[key]||palettes[key]||palettes.blue;
  for(const k of ['bg','sheet','side','soft','blue','primary'])root.style.removeProperty('--'+k);
  if(key!=='blue'){
    const bg=palette[dark?2:1],accent=palette[dark?4:3];
    root.style.setProperty('--bg',bg);
    root.style.setProperty('--sheet','color-mix(in srgb,'+bg+' '+(dark?'94':'38')+'%, white)');
    root.style.setProperty('--side','color-mix(in srgb,'+bg+' 95%, '+accent+')');
    root.style.setProperty('--soft','color-mix(in srgb,'+bg+' 90%, '+accent+')');
    root.style.setProperty('--blue',accent);root.style.setProperty('--primary',palette[3])
  }
}
function schemeSettings(){
  const options=el('div','scheme-options');
  for(const [value,label] of Object.entries(prefDefs.theme[2])){
    const miniature=el('div','scheme-preview '+value,el('i'),el('b'),el('span'));
    const b=button('',()=>{savePreference('theme',value);refreshPreferences()},'scheme');
    b.setAttribute('aria-pressed',String(prefs.theme===value));b.append(miniature,span(label));options.append(b)
  }
  return options
}
function themeSettings(q=''){
  const box=el('div','theme-list');
  // 一次保存两侧，避免整卡应用或删除时短暂切到中间状态。
  const select=(light,dark)=>{
    prefs.accentDark=dark;
    savePreference('accent',light);
    refreshPreferences()
  };
  const edit=importing=>{
    const fields=[['名称','自定义'],['浅色背景','#f6f8ff'],['深色背景','#101222'],['浅色强调色','#425acc'],['深色强调色','#90afff']].map(([name,init],i)=>{
      const c=input(name,init);c.maxLength=36;if(i)c.type='color';return c
    });
    const pasted=Object.assign(el('textarea'),{rows:5,placeholder:'粘贴复制的主题内容'});
    const save=()=>{
      let value=fields.map(x=>x.value.trim());
      if(importing)try{value=JSON.parse(pasted.value)}catch{value=null}
      if(!validTheme(value)){notify('请核对主题名称和颜色格式');return}
      const light=c=>[1,3,5].reduce((sum,n,i)=>sum+[.2126,.7152,.0722][i]*parseInt(c.slice(n,n+2),16),0);
      if(light(value[1])<185||light(value[2])>82||light(value[3])>144||light(value[4])<108){
        notify('请使用浅色和深色背景，并选择对比更清晰的强调色');return
      }
      const id='local-'+randomID().slice(0,8);ownThemes[id]=value;
      storage('localStorage',paletteKey(),JSON.stringify(ownThemes));
      closeSheet();select(id,id)
    };
    sheet(importing?'添加主题':'创建主题',...(importing?[pasted]:fields.map(c=>field(c.placeholder,c))),button('保存并应用',save,'primary'))
  };
  box.append(row(button('创建主题',()=>edit(false),'','palette'),button('添加主题',()=>edit(true),'','plus')));
  for(const [key,value] of Object.entries({...palettes,...ownThemes})){
    if(q&&!value[0].toLowerCase().includes(q))continue;
    const light=key===prefs.accent,dark=key===prefs.accentDark;
    const item=button(span(value[0]),()=>select(key,key),'theme-item');
    item.setAttribute('aria-pressed',light===dark?String(light):'mixed');
    const sun=button('',()=>select(key,prefs.accentDark),'theme-day','sun');
    const moon=button('',()=>select(prefs.accent,key),'theme-night','moon');
    sun.setAttribute('aria-label','浅色 · '+value[0]);sun.setAttribute('aria-pressed',String(light));
    moon.setAttribute('aria-label','深色 · '+value[0]);moon.setAttribute('aria-pressed',String(dark));
    const orb=el('span','theme-orb',sun,moon);
    for(const [i,token] of ['day','night','day-accent','night-accent'].entries())
      orb.style.setProperty('--'+token,value[i+1]);
    const actions=el('div','theme-actions',actionIcon('复制主题 '+value[0],'copy',()=>copyText(JSON.stringify(value))));
    if(ownThemes[key])actions.prepend(actionIcon('移除主题 '+value[0],'trash',()=>{
      delete ownThemes[key];storage('localStorage',paletteKey(),JSON.stringify(ownThemes));
      if(light||dark)select(light?'blue':prefs.accent,dark?'blue':prefs.accentDark);
      else refreshPreferences()
    }));
    box.append(el('div','theme-card',item,orb,actions))
  }
  return box
}

function projectDefaults(project){
  for(const id of [project,'all']){
    let saved;
    try{saved=JSON.parse(storage('localStorage',prefKey()+'.project.'+id))}catch{}
    if(saved?.host)return {host:true,agent:sharedHost?.agent,model:sharedHost?.model||''};
    if(typeof saved?.model==='string'&&S.agents.some(a=>a.available&&a.id===saved.agent))return saved
  }
  return {}
}
function defaultSettings(){
  if(!canWrite())return hint('此设备只读，无法新建会话。');
  const scope=el('select','',option('所有项目','all'),...[...S.projects.values()].map(t=>option(t.title,t.project)));
  const active=S.threads.get(S.prefBack?.thread);
  if(active)scope.value=active.project;
  const key=()=>prefKey()+'.project.'+scope.value;
  const first=S.agents.find(a=>a.available);
  if(!first)return hint('暂无可用模型，请先在主机上安装客户端或登录。');
  const choose=button('',()=>openOptions(target,'model',choose),'bare default-model');
  choose.setAttribute('aria-label','选择默认模型');
  const target={onPick(agent,model,name){
    this.host=false;
    target.agent=agent;target.model=model;
    const label=name||flatOptions(S.models.get(agent)).find(o=>o.value===model)?.name||model||'沿用项目最近选择';
    choose.replaceChildren(providerMark(agent,model),grow(span(label),el('small','ell',agentName(agent))),icon('next'))
  }};
  function selected(){
    const saved=projectDefaults(scope.value);
    target.onPick(saved.agent||first.id,saved.model||'');
    if(saved.host)followHost()
  }
  function followHost(){
    target.host=true;
    target.agent=sharedHost?.agent||first.id;
    target.model=sharedHost?.model||'';
    choose.replaceChildren(grow(span('跟随主机'),el('small','ell',[agentName(target.agent),target.model].filter(Boolean).join(' · '))),icon('next'))
  }
  scope.setAttribute('aria-label','应用范围');
  scope.onchange=selected;
  const reset=button('恢复默认',()=>{storage('localStorage',key(),null);selected();notify('已恢复默认设置')},'bare');
  const save=button('保存',()=>{
    const {agent,model}=target;
    if(!target.host&&!model){notify('请选择模型或跟随主机');return}
    if(!target.host&&!S.agents.some(a=>a.id===agent&&a.available)){notify('当前账号已不可用，请重新选择');return}
    storage('localStorage',key(),JSON.stringify(target.host?{host:true}:{agent,model}));
    notify('已保存新会话默认模型')
  },'primary');
  selected();
  return el('div','pref-row defaults-editor',field('应用范围',scope),choose,
    p('仅本机生效，项目设置优先。重置后沿用上级设置或最近选择。'),
    row(reset,grow(),button('跟随主机',followHost,'bare'),save))
}
