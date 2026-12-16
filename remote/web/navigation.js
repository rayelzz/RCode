'use strict';
// 手机和桌面共享同一份项目、会话与标记。窄屏从列表推入对话，宽屏同时保留两栏。
Object.assign(glyphs,{
  image:'M3 4h18v16H3zM3 16l6-6 6 6 3-3 3 3M16 8h.1',
  // 回复栏沿用手机的线宽和尺寸，分叉、改动按桌面 ui_icon_reply_git 的坐标绘制。
  replyCopy:'M10 8h10a2 2 0 0 1 2 2v10a2 2 0 0 1-2 2H10a2 2 0 0 1-2-2V10a2 2 0 0 1 2-2ZM4 16a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2h10a2 2 0 0 1 2 2',
  replyCheck:'M20 6 9 17l-5-5',
  replyFork:'M2 5a3 3 0 1 0 6 0 3 3 0 1 0-6 0ZM16 5a3 3 0 1 0 6 0 3 3 0 1 0-6 0ZM9 19a3 3 0 1 0 6 0 3 3 0 1 0-6 0ZM5 8a4 4 0 0 0 4 4h6a4 4 0 0 0 4-4M12 12v4',
  replyStop:'M5 3h14a2 2 0 0 1 2 2v14a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2Z',
  replyChanges:'M6 3v12M15 6a3 3 0 1 0 6 0 3 3 0 1 0-6 0ZM3 18a3 3 0 1 0 6 0 3 3 0 1 0-6 0ZM18 9a9 9 0 0 1-9 9',
  revert:'M3 12a9 9 0 1 0 9-9 9 9 0 0 0-6.74 3.03L3 8M3 3v5h5',
  reply:'M22 17a2 2 0 0 1-2 2H6.83a2 2 0 0 0-1.42.59l-2.2 2.2A.71.71 0 0 1 2 21.29V5a2 2 0 0 1 2-2h16a2 2 0 0 1 2 2Z',
  translate:'M2 5h12M8 3v2M5 8c2 5 5 6 7 7M12 5c-1 6-5 10-10 12M12 21l5-13 5 13M14 17h6',
  drawer:'M4 4h16a1 1 0 0 1 1 1v14a1 1 0 0 1-1 1H4a1 1 0 0 1-1-1V5a1 1 0 0 1 1-1M9 4v16M16 9l-3 3 3 3',
  panel:'M5 3h14a2 2 0 0 1 2 2v14a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2M4 15h16',
  right:'M5 3h14a2 2 0 0 1 2 2v14a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2M15 4v16',
  details:'M5 3h14a2 2 0 0 1 2 2v14a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2M8 8h8m-8 4h8m-8 4h8',
  tasks:'M21 12a9 9 0 1 1-18 0 9 9 0 1 1 18 0M12 12h.1',
  chart:'M5 20v-7M12 20V4M19 20V8',
  reset:'M3 4v6h6M4 10a8 8 0 1 1 1 7',
  sidebar:'M4 4h16a1 1 0 0 1 1 1v14a1 1 0 0 1-1 1H4a1 1 0 0 1-1-1V5a1 1 0 0 1 1-1M9 4v16',
  more:'M5 12h.1M12 12h.1M19 12h.1',
  edit:'M14 5H5a2 2 0 0 0-2 2v12a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2v-9M10 11l9-9 3 3-9 9-4 1z',
  check:'M4 13l5 5L20 6',down:'M6 9l6 6 6-6',arrow:'M5 11l7 7 7-7M12 4v14',
  side:'M4 14H3V4h14v4m-9 3h13v9h-4l-3 3v-3H8z',
  pin:'M14 3l7 7M16 5l-7 5H6l-2 2 8 8 2-2v-3l5-7M8 16l-6 6',
  archive:'M3 4h18v4H3zM5 8v12h14V8m-9 5h4',
  restore:'M3 12a9 9 0 1 1 3 7M3 5v7h7M12 7v5l3 2',
  clock:'M21 12a9 9 0 1 1-18 0 9 9 0 1 1 18 0M12 7v5l3 2',
  trash:'M4 6h16M9 6V3h6v3M6 6l1 15h10l1-15M10 10v7M14 10v7',
  settings:'M10 2h4l.7 2.6 2 .9 2.4-1.3 2 3.5-2 1.8.2 2.5-.2 2.5 2 1.8-2 3.5-2.4-1.3-2 .9L14 22h-4l-.7-2.6-2-.9-2.4 1.3-2-3.5 2-1.8-.2-2.5.2-2.5-2-1.8 2-3.5 2.4 1.3 2-.9zM16 12a4 4 0 1 1-8 0 4 4 0 1 1 8 0',
  sort:'M3 6h6m4 0h8M9 4v4M3 12h12m4 0h2m-6-2v4M3 18h4m4 0h10m-14-2v4',
  branch:'M6 3v12m0 0a3 3 0 1 0 0 6 3 3 0 1 0 0-6m0-1c7 0 12-1 12-6m0 0a3 3 0 1 0 0-6 3 3 0 1 0 0 6',
  host:'M3 4h18v12H3zM8 20h8m-4-4v4',
  command:'M9 9V6a3 3 0 1 0-3 3h12a3 3 0 1 0-3-3v12a3 3 0 1 0 3-3H6a3 3 0 1 0 3 3z',
  mic:'M9 5a3 3 0 1 1 6 0v7a3 3 0 0 1-6 0zM5 10v2a7 7 0 0 0 14 0v-2M12 19v3',
  sun:'M12 2v2m0 16v2M2 12h2m16 0h2M5 5l1 1m12 12 1 1M5 19l1-1M18 6l1-1M17 12a5 5 0 1 1-10 0 5 5 0 1 1 10 0',
  chat:'M4 4h16a1 1 0 0 1 1 1v11a1 1 0 0 1-1 1H9l-6 4V5a1 1 0 0 1 1-1',
  bolt:'M14.5 2.5 4 14.5h6l-.5 7L20 9.5h-6z',link:'M10 13a5 5 0 0 0 7 0l4-4a5 5 0 0 0-7-7l-2 2M14 11a5 5 0 0 0-7 0l-4 4a5 5 0 0 0 7 7l2-2',
  layers:'M12 3l10 5-10 5L2 8zM2 12l10 5 10-5M2 16l10 5 10-5',
  agent:'M7 6h10a4 4 0 0 1 4 4v6a3 3 0 0 1-3 3H6a3 3 0 0 1-3-3v-6a4 4 0 0 1 4-4M12 3v3m-4 5v2m8-2v2M3 12H1m20 0h2',
  info:'M12 10v7m0-11v.1M21 12a9 9 0 1 1-18 0 9 9 0 1 1 18 0',
  terminal:'M4 5l7 7-7 7m9-1h7',changes:'M5 3v11a4 4 0 0 0 4 4h6m-4-6 5-6-5-4M5 14c0-5 2-8 9-8M21 18a3 3 0 1 1-6 0 3 3 0 1 1 6 0',
  refresh:'M20 9a8 8 0 1 0 0 6M20 3v6h-6',
  fileCode:'M8 8l-5 4 5 4m8-8 5 4-5 4M14 4l-4 16',expand:'M4 9V4h5M15 4h5v5M4 15v5h5m6 0h5v-5',
  list:'M3 6h1m4 0h13M3 12h1m4 0h13M3 18h1m4 0h13'
});
const actionIcon=(name,symbol,run,cls='')=>{
  const b=button('',run,'bare icon '+cls,symbol);
  b.title=name;b.setAttribute('aria-label',name);return b
};
function menuItem(label,symbol,run,detail=''){
  const b=button('',run,'menu-item',symbol);
  b.append(grow(span(label)),detail?el('small','ell',detail):document.createTextNode(''));return b
}
function threadTitle(t){
  if(t.title&&!t.title.startsWith('\x01'))return t.title;
  return t.side?'新侧聊':t.source?'分叉会话':'新会话'
}
function projectBadge(t){
  const name=t?.title||'RCode',parts=name.split(/[. _/\\-]+/).filter(Boolean);
  const initials=parts.length>1?parts.map(p=>Array.from(p)[0]):name.match(/[A-Z0-9]/g);
  const letters=/^\p{Script=Han}/u.test(name)?Array.from(name)[0]:
    (initials?.length>1?initials:Array.from(name)).slice(0,2).join('').toUpperCase();
  const label=t?.tile||letters,chars=Array.from(label);
  const badge=el('span','project-mark',label);
  if(chars.length>2){
    const style=/^[A-Z0-9]+$/i.test(label)?'compact':'stacked';
    badge.replaceChildren(el('span','mark-text '+style,chars.slice(0,2).join(''),el('span','',chars.slice(2).join(''))))
  }
  let hash=0;for(const c of name)hash=(hash*31+c.codePointAt(0))>>>0;
  badge.style.setProperty('--project-hue',String([7,25,48,149,179,205,235,264,312,351][hash%10]));
  return badge
}
function projectsByActivity(){
  const recent=new Map();
  for(const t of S.threads.values())recent.set(t.project,Math.max(recent.get(t.project)||0,t.updated||0));
  return [...S.projects.values()].sort((a,b)=>(recent.get(b.project)||0)-(recent.get(a.project)||0))
}
function projectPicker(selected,choose){
  const search=input('搜索项目');search.type='search';
  const list=el('div','scroll project-list');
  const draw=()=>{
    const q=search.value.trim().toLowerCase();
    list.replaceChildren(...projectsByActivity().filter(p=>(p.title+' '+p.path).toLowerCase().includes(q)).map(p=>{
      const b=button('',()=>{closeSheet();choose(p.project)},'menu-item');
      b.append(projectBadge(p),grow(span(p.title),el('small','ell',p.path)));
      if(p.project===selected)b.append(icon('check'));
      return b
    }));
    if(!list.children.length)list.append(blank('没有匹配的项目'))
  };
  search.oninput=draw;draw();
  sheet('选择项目',search,list)
}
function filterProject(id){
  $('#filter').value=id;
  listMode='all';$('#list').scrollTop=0;renderProjects();searchThreads()
}
function renderProjects(){
  const sel=$('#filter'),value=sel.value,projects=projectsByActivity();
  sel.replaceChildren(option('全部项目',''),...projects.map(p=>option(p.title,p.project)));
  sel.value=S.projects.has(value)?value:'';
  const chip=(name,id)=>{
    const b=button(name,()=>filterProject(id),'chip');
    b.setAttribute('aria-pressed',String(id===sel.value));return b
  };
  const host=$('#projects'),shown=projects.slice(0,8);
  if(sel.value&&!shown.some(p=>p.project===sel.value))shown[7]=S.projects.get(sel.value);
  const all=chip('全部','');
  hold(all,filterThreads);
  host.replaceChildren(all,...shown.map(p=>chip(p.title,p.project)));
  if(projects.length>8)host.append(button('更多…',()=>projectPicker(sel.value,filterProject),'chip'));
  host.append(actionIcon('项目与筛选','sort',filterThreads));
}
const snoozed=t=>t.snoozed>Date.now()/1000;
const childrenOf=(t,side=true)=>[...S.threads.values()].filter(c=>c.source===t.thread&&c.side===side&&!c.archived)
  .sort((a,b)=>b.updated-a.updated||Number(b.thread)-Number(a.thread));
function urgency(t,children=[]){
  const all=[t,...children];
  return all.some(x=>x.waiting)?'warn':all.some(running)?'on':all.some(x=>x.status===3)?'danger':all.some(x=>x.unread)?'blue':''
}
function relativeTime(at){
  if(!at)return '';
  const seconds=Math.max(0,Date.now()/1000-at);
  if(prefs.time==='exact'||seconds>=604800)return formatTime(at);
  return seconds<60?'刚刚':seconds<3600?Math.floor(seconds/60)+'分':seconds<86400?Math.floor(seconds/3600)+'时':Math.floor(seconds/86400)+'天'
}
function threadAgents(t){
  if(!prefs.agentIcons)return null;
  const current=t.agent||t.next;
  if(!t.previousAgents?.length)return providerMark(current);
  const ids=[...t.previousAgents,current];
  const group=el('span','thread-agents',...ids.map(id=>providerMark(id)));
  group.title=ids.map(agentName).join(' → ');
  return group
}
function threadEntry(t,kids=[]){
  const level=urgency(t,kids),name=threadTitle(t),proj=S.projects.get(t.project);
  const line=el('div','thread-row'+(t.thread===S.current?' selected':''));
  const entry=button('',()=>{
    if(line.classList.contains('revealed')){line.classList.remove('revealed');return}
    if(!$('#sheet').open)selectThread(t.thread)
  },'entry');
  entry.dataset.thread=t.thread;
  const text=el('b','ell',name),main=el('div','thread-headline',text);
  const mark=projectBadge(proj);
  if(level==='blue'||t.unread){mark.append(el('i','unread'));entry.classList.add('unread')}
  if(t.source)main.append(icon(t.side?'side':'fork'));
  if(kids.length)main.append(el('small','side-count',icon('side'),String(kids.length)));
  if(draftExists(t.thread)||draftExists('side:'+t.thread))main.append(el('small','blue','草稿'));
  const active=[t,...kids].find(running);
  const date=el('time',level==='danger'||t.result===2?'danger':'',level==='danger'||t.result===2?'失败':prefs.time==='none'?'':relativeTime(t.updated));
  if(active){
    date.className='running';date.dataset.clock=active.thread;date.textContent=duration(active)
  }
  const caption=el('small','ell',[proj.title,t.branch].filter(Boolean).join(' · '));
  const provider=threadAgents(t);
  entry.append(mark,grow(main,prefs.rows==='detail'?caption:null),el('div','row-meta',date,provider));
  if(prefs.rows==='compact')entry.classList.add('single');
  if(canWrite()&&!t.controlled&&!t.side&&!t.archived){
    const action=(label,symbol,run)=>button(label,()=>{
      line.classList.remove('revealed');run()
    },'',symbol);
    line.append(el('div','row-actions',
      action(t.pinned?'取消置顶':'置顶','pin',()=>togglePin(t)),
      action(snoozed(t)?'放回':'稍后','clock',()=>snoozed(t)?markThread(t,'snooze',0):remindLater(t)),
      action('归档','archive',()=>archiveThread(t))))
  }
  hold(entry,()=>threadMenu(t));
  line.append(entry,actionIcon(name+' 的操作','more',()=>threadMenu(t),'entry-more'));
  return line
}
function hostPath(path,cls=''){
  // 长路径优先保留主机名和最后一级目录，完整路径仍可从详情查看。
  const slash=path.lastIndexOf('/');
  const place=el('small','host-path '+cls,span(S.host.label+' · '),span(path.slice(0,slash+1)),span(path.slice(slash+1)));
  place.title=path;
  return place
}
function requestEntry(t){
  const ask=t.ask||{},project=S.projects.get(t.project);
  const b=button('',()=>{
    selectThread(t.thread);
    if(current()===t)$('#ask .ask-detail')?.click()
  },'request-entry entry');
  const summary=ask.detail?.startsWith('{')?ask.title:ask.detail||ask.title;
  b.dataset.thread=t.thread;
  b.append(el('span','request-mark',icon('shield')),grow(el('strong','ell',agentName(t.agent)+' · '+(summary||'等待确认')),
    hostPath(t.worktree||project.path||''),el('small','ell',threadTitle(t))),el('span','go','查看',icon('next')));
  hold(b,()=>threadMenu(t));return b
}
const closedGroups=new Set();
let listMode='all',listLimit=80;
function renderList(){
  const project=$('#filter').value,q=$('#search').value.trim().toLowerCase();
  if(listMode==='archive'){renderArchive(project,q);return}
  const children=new Map(),groups=new Map();
  for(const t of S.threads.values())if(t.side&&!t.archived&&S.threads.has(t.source)){
    if(!children.has(t.source))children.set(t.source,[]);
    children.get(t.source).push(t)
  }
  const list=[];
  let later=0,archived=0;
  for(const t of S.threads.values()){
    if(!S.projects.has(t.project)||!t.title||project&&project!==t.project)continue;
    if(t.archived){if(!t.side)archived++;continue}
    const matches=x=>threadTitle(x).toLowerCase().includes(q);
    if(t.side&&!t.waiting&&(!q||!matches(t)))continue;
    if(q&&!matches(t)&&!S.projects.get(t.project).title.toLowerCase().includes(q))continue;
    const kids=children.get(t.thread)||[];
    if(snoozed(t))later++;
    if(listMode==='pending'&&!t.waiting||listMode==='running'&&![t,...kids].some(running)||
      listMode==='unread'&&![t,...kids].some(x=>x.unread)||listMode==='later'&&!snoozed(t))continue;
    if(snoozed(t)&&!t.waiting&&!q&&listMode==='all')continue;
    list.push(t)
  }
  list.sort((a,b)=>prefs.sort==='name'?threadTitle(a).localeCompare(threadTitle(b)):
    prefs.sort==='created'?Number(b.thread)-Number(a.thread):b.updated-a.updated||Number(b.thread)-Number(a.thread));
  const today=new Date();today.setHours(0,0,0,0);
  const yesterday=new Date(today);yesterday.setDate(today.getDate()-1);
  for(const t of list){
    const active=[t,...(children.get(t.thread)||[])].some(running);
    const recent=prefs.group==='project'?t.project:prefs.sort!=='recent'?'recent':t.updated*1000>=today?'today':t.updated*1000>=yesterday?'yesterday':'earlier';
    const key=t.waiting?'pending':t.pinned?'pinned':prefs.working&&active?'working':recent;
    if(!groups.has(key))groups.set(key,[]);
    groups.get(key).push(t)
  }
  const target=$('#list'),content=document.createDocumentFragment();
  if(listMode!=='all')content.append(button(({running:'运行中',pending:'等你',unread:'未读',later:'稍后处理'})[listMode]+' ×',()=>{listMode='all';renderList()},'chip blue'));
  const rank=key=>['pending','pinned','working'].indexOf(key)===-1?3:['pending','pinned','working'].indexOf(key);
  let left=listLimit,recentShown=false;
  for(const [key,threads] of [...groups].sort(([a],[b])=>rank(a)-rank(b))){
    const proj=S.projects.get(key),recency=['today','yesterday','earlier'].includes(key);
    const label=proj?.title||({pending:'等你',recent:'最近',working:'运行中',pinned:'置顶',today:'今天',yesterday:'昨天',earlier:'更早'})[key];
    const collapsed=closedGroups.has(key)&&!q;
    const toggle=button('',()=>{if(!closedGroups.delete(key))closedGroups.add(key);renderList()},'group-toggle');
    toggle.setAttribute('aria-expanded',String(!collapsed));
    if(recency){
      if(!recentShown)content.append(el('h2','group-head','最近'));
      recentShown=true;toggle.classList.add('day-label')
    }
    if(key==='pinned')toggle.append(icon('pin'));
    toggle.append(span(label),el('small','',String(threads.length)));
    if(collapsed)toggle.append(icon('next'));
    const header=el('div','group-head'+(recency?' day':''),toggle);
    if(proj&&canWrite())header.append(actionIcon('在 '+label+' 新建会话','plus',()=>createThread(key)));
    content.append(header);
    if(collapsed)continue;
    for(const t of threads){
      if(left--<=0)break;
      content.append(key==='pending'?requestEntry(t):threadEntry(t,children.get(t.thread)))
    }
    if(left<0)break
  }
  if(left<0)content.append(button('显示更多会话',()=>{listLimit+=80;renderList()},'bare full'));
  if(!groups.size&&!q&&S.projects.size&&listMode==='all')
    content.append(el('div','intro',icon('chat'),title('还没有会话'),p(canWrite()?'点右下角开始新对话':'当前项目暂无可查看的会话')));
  else if(!groups.size)content.append(blank(q?'没有找到匹配的会话':S.projects.size?'暂无符合条件的会话':'请在工作主机上添加项目，并核对设备授权范围。'));
  addSearchHits(content,q);
  if(!q&&listMode==='all'){
    const foot=el('div','list-foot');
    for(const [label,count,run] of [['稍后处理',later,()=>{listMode='later';renderList()}],['已归档',archived,showArchive]]){
      const b=button('',run,'bare foot-link');b.append(grow(label),span(String(count)),icon('next'));foot.append(b)
    }
    content.append(foot)
  }
  // 主机推送可能在侧滑中重绘列表，只跟随同一条会话。
  const open=target.querySelector('.thread-row.revealed .entry')?.dataset.thread;
  target.replaceChildren(content);
  if(open)threadRow(open)?.classList.add('revealed');
  badges()
}
function showArchive(){
  listMode='archive';$('#list').scrollTop=0;renderList()
}
function renderArchive(project,q){
  const rows=[...S.threads.values()].filter(t=>t.archived&&!t.side&&S.projects.has(t.project)&&
    (!project||project===t.project)&&threadTitle(t).toLowerCase().includes(q)).sort((a,b)=>b.updated-a.updated);
  const list=$('#list');
  list.replaceChildren(button('已归档 ×',()=>{listMode='all';renderList()},'chip blue'));
  if(!rows.length)list.append(blank(q?'没有找到匹配的会话':'还没有已归档的会话。'));
  for(const t of rows){
    const item=el('div','pref-row',grow(span(threadTitle(t)),p(S.projects.get(t.project).title)));
    if(t.previousAgents?.length&&prefs.agentIcons)item.append(threadAgents(t));
    item.append(actionIcon('查看归档','thread',()=>selectThread(t.thread)));
    if(canWrite())item.append(actionIcon('恢复会话','restore',()=>dispatch({op:'archive',thread:t.thread,seq:0})));
    list.append(item)
  }
  badges()
}
// 目录仅来自已授权项目及其会话。工作树用同一份列表筛选。
function manageProjects(){
  const list=stack(),only=Object.assign(el('input','switch'),{type:'checkbox'});
  const trees=new Map();
  for(const t of S.threads.values())if(t.worktree){
    if(!trees.has(t.project))trees.set(t.project,new Set());
    trees.get(t.project).add(t.worktree)
  }
  const render=()=>{
    list.replaceChildren();
    for(const t of projectsByActivity()){
      const paths=trees.get(t.project)||new Set();
      if(only.checked&&!paths.size)continue;
      const choose=()=>{closeSheet();$('#search').value='';filterProject(t.project)};
      list.append(menuItem(t.title,'folder',choose,paths.size?paths.size+' 个工作树':''),
        el('div','pref-path',t.path),...[...paths].map(path=>el('div','pref-path',path)))
    }
    if(!list.childElementCount)list.append(blank(only.checked?'没有独立工作树':'暂无授权项目'))
  };
  only.onchange=render;
  sheet('项目管理',el('label','pref-row',grow('仅显示有工作树的项目'),only),list);
  render()
}
function filterThreads(){
  const choices=[['all','全部会话'],['pending','待我处理'],['running','运行中'],['unread','未读'],['later','稍后']];
  const projects=$('#filter').cloneNode(true);
  projects.removeAttribute('id');projects.hidden=false;projects.value=$('#filter').value;
  projects.onchange=()=>{$('#filter').value=projects.value;searchThreads();closeSheet()};
  sheet('项目与筛选',field('项目',projects),...choices.map(([id,label])=>menuItem(label,listMode===id?'check':'thread',()=>{listMode=id;renderList();closeSheet()})),
    menuItem('项目管理','folder',manageProjects),preference('group'),preference('sort'),menuItem('已归档','archive',()=>{closeSheet();showArchive()}))
}
function home(){
  leavePage();panel('home');
  if($('#search').value)searchThreads()
}
function selectThread(id){
  if(id===S.current&&!S.sideDraft&&S.route==='chat')return;
  if(!connected()){notify('请等待重新连接');return}
  openChat(id)
}
function openChat(id,restoring=false){
  const t=S.threads.get(id);if(!t)return;
  const wasSide=S.sideDraft||current()?.side;
  if(!restoring){mentionVersion++;closeFind();stopSpeech();window.speechSynthesis?.cancel();S.originFocus=null}
  releaseVisuals();
  closeOptions();closeSheet();
  if(S.route==='usage')endUsage();
  if(S.current&&S.current!==id&&S.route==='chat')draft().pos=view.scrollTop;
  if(t.side&&!wasSide)saveMainView(S.threads.get(t.source));
  if(!t.side){$('#side-base')?.remove();$('#stage').classList.remove('full-sheet')}
  S.create=null;S.workProject='';S.turns=[];S.usageBack=null;
  if(!restoring||id!==S.current){endWorkspace();S.sideDraft=false;S.tab='messages'}
  S.current=id;S.page=0;S.total=0;S.version=0;S.items.clear();
  const d=draft();
  panel('chat');$('#messages').replaceChildren(blank('正在加载最近消息…'));
  textBox.value=d.text;sizeDraft();renderDraftPreview();renderTopic();composer();renderAsk(true);
  write({op:'watch',thread:id});requestOptions(t);watchChatChanges(t);$('#commands').hidden=true;
  if(t.unread&&!t.archived&&canWrite()&&t.turn&&!running(t))dispatch({op:'seen',turn:t.turn});
  if(S.tab!=='messages')goTab(S.tab,true);
  else{$('#dialogue').hidden=false;$('#workspace').hidden=true}
}
function renderTopic(){
  const t=current();if(!t||S.route!=='chat')return;
  const parent=S.threads.get(t.source);
  const kids=childrenOf(t),level=urgency({},kids);
  const back=$('#back'),side=$('#side'),node=$('#topic');
  const nested=S.sideDraft||t.side;
  $('#app').classList.toggle('in-side',!!nested);
  back.setAttribute('aria-label',nested?'返回主会话':'返回会话列表');
  back.replaceChildren(icon(nested?'down':'back'));
  $('#name').textContent=S.sideDraft?'新侧聊':t.side?'侧聊 · '+threadTitle(t):threadTitle(t);
  if(nested)$('#name').append(icon('down'));
  $('#subtitle').textContent=[S.host.label,project()?.title,t.branch].filter(Boolean).join(' · ');
  $('#host').title=nested?'切换侧聊':'会话信息';$('#host').setAttribute('aria-label',$('#host').title+' · '+threadTitle(t));
  side.hidden=!!nested||!kids.length;
  side.className='glass icon '+level;side.replaceChildren(icon('side'));
  if(kids.length)side.append(el('small','count',String(kids.length)));
  const changes=$('#chat-changes');
  changes.hidden=!!nested||!prefs.navGit||!t.changeCount;
  changes.textContent='± '+(t.changeCount||0);
  $('#more').hidden=!!S.sideDraft;
  node.hidden=!nested&&!t.source;
  if(!node.hidden){
    if(nested){
      if(!node.querySelector('.grip'))node.replaceChildren(sheetHandle($('#stage'),goBack))
    }else{
      const b=button('',()=>parent?jumpTo(parent.thread,t.detached?0:t.sourceSeq):notify('来源会话已移除'),'source-link','fork');
      b.append(span(parent?threadTitle(parent):t.sourceTitle||'来源已移除'),el('strong','','第 '+t.sourceTurn+' 轮'));
      node.replaceChildren(b,el('small','',t.detached?'独立历史':t.portable?'按文字接续 · 共用当前文件':'共用当前文件'))
    }
  }
  document.title=(prefs.titleStatus&&t.waiting?'待确认 · ':prefs.titleStatus&&running(t)?'运行中 · ':'')+threadTitle(t)+' · RCode'
}
function goBack(){
  if(closeThreadActions())return;
  if(S.route==='preferences'&&!prefsPage&&$('#preferences input[type=search]')?.value){openSettings();return}
  if(!$('#find-message').hidden){closeFind();return}
  if(S.route==='preferences'&&prefsPage){settingsBack();return}
  if(S.route==='preferences'&&S.prefBack){returnFromSettings();return}
  if(S.route==='usage'&&S.usageBack){returnFromUsage();return}
  if(S.route==='work'&&workBack())return;
  if(S.sideDraft){closeSideDraft();return}
  if(current()?.side&&S.threads.has(current().source)){selectThread(current().source);return}
  if(S.route==='home'){
    if(!$('.find-row').hidden)searchMode(false);
    else if(listMode!=='all'){listMode='all';renderList()}
    else if($('#filter').value)filterProject('')
    return
  }
  home()
}
function searchMode(show){
  $('.find-row').hidden=!show;$('#home .page-head').hidden=show;
  if(show){S.listPos=$('#list').scrollTop;$('#search').focus()}
  else{$('#search').value='';searchThreads();$('#list').scrollTop=S.listPos||0}
}
function bindNavigation(){
  for(const [selector,symbol] of Object.entries({'find-threads':'search',latest:'arrow',speak:'mic'}))
    $('#'+selector).append(icon(symbol));
  $('#back').onclick=goBack;
  $('#find-threads').onclick=()=>searchMode(true);
  $('#cancel-search').onclick=()=>searchMode(false);
  $('#side').onclick=()=>sideMenu(current());
  $('#more').onclick=()=>threadMenu(current());
  $('#chat-changes').onclick=()=>goTab('changes');
  $('#work-back').onclick=()=>goTab('messages');
  $('#speak').onclick=()=>toggleSpeech();
  const dialogs=()=>document.querySelector('dialog[open]');
  const dlg=$('#sheet');
  dlg.addEventListener('click',e=>{
    if(e.target!==dlg)return;
    const r=dlg.getBoundingClientRect();
    if(e.clientX<r.left||e.clientX>r.right||e.clientY<r.top||e.clientY>r.bottom)closeSheet()
  });
  document.addEventListener('keydown',e=>{
    if(e.key!=='Escape'||e.isComposing||dialogs()||!S.session)return;
    if(!$('#commands').hidden){mentionVersion++;$('#commands').hidden=true;return}
    goBack()
  });
  document.addEventListener('visibilitychange',()=>{if(document.hidden)stopSpeech()});
  window.addEventListener('popstate',e=>{
    // 页面内右滑或点返回已切过界面，浏览器补退的这一步不能再触发一次返回。
    if(syncingBack||e.state?.detail){syncingBack=false;armBack();return}
    if(!S.session)return;
    if($('#option-panel').open)closeOptions();
    else if(dlg.open)closeSheet();
    else goBack();
    armBack()
  })
}
let syncingBack=false;
function chatDetail(){
  return workDetail()||S.route==='preferences'&&!!S.prefBack?.thread||S.route==='usage'&&!!S.usageBack
}
function armBack(){
  if(!S.session||S.route==='pair'||syncingBack)return;
  // 在隐藏对话前保留它的历史记录，系统边缘右滑才能预览原会话。工作区内切页共用这一层。
  if(history.state?.detail){
    // 从差异设置回到工作区会同步经过对话，等这次切页结束再判断。
    if(!chatDetail())queueMicrotask(()=>{
      if(!syncingBack&&history.state?.detail&&!chatDetail()&&S.session){
        syncingBack=true;history.back()
      }
    });
    return
  }
  if(S.route==='home')return;
  if(!history.state?.chat)history.pushState({chat:true},'',location.href);
  if(chatDetail())history.pushState({chat:true,detail:true},'',location.href)
}
function releaseNavigation(){
  stopSpeech();window.speechSynthesis?.cancel();closeFind();cancelLookup();closedGroups.clear();listMode='all';
  S.sideDraft=false;S.originFocus=null;S.openAfter=null;
  $('#side-base')?.remove();
  for(const name of ['label','count','thread'])delete $('#live').dataset[name];
  $('#stage').classList.remove('full-sheet');S.prefBack=null;
  for(const id of ['preferences','commands','queue','composer-meta','subtitle','config','draft-preview','model','read-status','side','projects','usage','work-project','new-project','live'])$('#'+id).replaceChildren();
  $('#name').textContent=S.host?.label||'RCode';$('#host').removeAttribute('aria-label');$('#host').title='';
  $('#picker').value=$('#camera').value=$('#album').value='';
  $('.find-row').hidden=true;$('#home .page-head').hidden=false;listLimit=80
}

// 一次订阅一个获准项目的消息索引，切换筛选时取消旧订阅。
let lookup=null,searchTimer;
function cancelLookup(){
  clearTimeout(searchTimer);
  if(lookup?.project&&connected())write({op:'search',text:''});
  lookup=null
}
function searchThreads(){
  listLimit=80;cancelLookup();renderList();
  const text=$('#search').value.trim(),filter=$('#filter').value;
  if(!text||!connected()||!listVisible()||new TextEncoder().encode(text).length>256)return;
  lookup={text,projects:filter?[filter]:[...S.projects.keys()],hits:[]};
  searchTimer=setTimeout(nextLookup,240)
}
function nextLookup(){
  if(!lookup||!listVisible())return;
  const project=lookup.projects.shift();
  lookup.project=project;
  if(project)write({op:'search',project,text:lookup.text});
  else if(connected())write({op:'search',text:''});
  renderList()
}
function searched(v){
  if(!listVisible()||lookup?.project!==v.project||lookup.text!==v.text)return;
  for(const hit of v.hits)if(S.threads.get(hit.thread)?.project===v.project&&lookup.hits.length<100)lookup.hits.push(hit);
  if(lookup.hits.length>=100)lookup.projects=[];
  nextLookup()
}
function addSearchHits(content,q){
  if(!q||!lookup)return;
  const hits=lookup.hits.filter(hit=>!S.threads.get(hit.thread)?.archived);
  if(hits.length)content.querySelector('.blank')?.remove();
  if(hits.length||lookup.project)content.append(el('h3','menu-label',lookup.project?'正在搜索消息…':'消息 · '+hits.length));
  for(const hit of hits){
    const t=S.threads.get(hit.thread);if(!t)continue;
    const b=button('',()=>{jumpTo(hit.thread,hit.seq)},'search-hit');
    b.append(el('span','ell',threadTitle(t)),el('small','',excerpt(hit.snippet)));content.append(b)
  }
}
