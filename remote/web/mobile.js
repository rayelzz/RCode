'use strict';
// 底部页签只切换一级页面。对话、会话改动和侧聊各自保留返回位置。
const splitLayout=matchMedia('(min-width:741px)');
const listVisible=()=>S.route==='home'||splitLayout.matches&&S.route!=='pair';
const workDetail=()=>S.route==='work'&&!!S.current;
function layoutPages(){
  closeThreadActions();
  const pair=S.route==='pair',chat=S.route==='chat',wide=splitLayout.matches;
  $('#stage').hidden=S.route==='home'&&!wide;
  $('#empty-stage').hidden=S.route!=='home';
  $('#home').hidden=!listVisible();
  $('#dock').hidden=pair||!wide&&(chat||workDetail());
  $('#app').classList.toggle('detail',workDetail());
  $('#app').classList.toggle('creating',chat&&!!S.create);
  $('#app').classList.toggle('in-side',chat&&(!!current()?.side||S.sideDraft));
  $('#dock').classList.remove('mini');
  const route=chat||workDetail()?'home':S.route;
  const tabs=[...$('#tabs').querySelectorAll('button')];
  tabs.forEach((b,i)=>{
    const active=route===b.dataset.route;
    b.setAttribute('aria-current',active?'page':'false');
    if(active)$('#tabs').style.setProperty('--index',i)
  });
  if(!pair){
    if(listVisible()){renderProjects();renderList()}
    else cancelLookup();
    if(!chat)document.title=tabs.find(x=>x.dataset.route===route)?.querySelector('span')?.textContent+' · RCode';
  }
  liveStatus()
}
function leavePage(keepDraft=false){
  closeSheet();closeOptions();closeFind();stopSpeech();window.speechSynthesis?.cancel();
  if(S.current&&S.tab==='messages'&&S.route==='chat')draft().pos=view.scrollTop;
  if(!keepDraft&&S.create&&!draftExists(draftKey())&&!S.create.unknown)S.drafts.delete(draftKey());
  if(S.current&&connected())write({op:'watch',thread:'0'});
  if(S.route==='usage')endUsage();
  endWorkspace();releaseVisuals();
  S.current=S.workProject='';S.create=null;S.sideDraft=false;S.tab='messages';
  S.turns=[];S.items.clear();S.originFocus=null;S.workTurn=0;S.usageBack=null;S.prefBack=null;
  $('#commands').hidden=true;mentionVersion++;
  $('#side-base')?.remove();
  $('#quote-selection')?.remove();
  $('#stage').classList.remove('full-sheet')
}
function goPage(route){
  if(route==='home')home();
  if(route==='work')openWorkspace();
  if(route==='usage')openUsage();
  if(route==='preferences')openSettings()
}
function restorePage(){
  const route=S.route;
  if(S.create&&S.projects.has(S.create.project))createThread(S.create.project,true);
  else if(S.current&&current())openChat(S.current,true);
  else if(route==='work'&&S.workProject)openWorkspace(S.workProject,S.tab);
  else if(route==='usage')openUsage(usage.section);
  else if(route==='preferences')openSettings(prefsPage);
  else home();
  if(listVisible()&&$('#search').value)searchThreads()
}
function segment(entries,value,onChange,label){
  const items=el('div','slide-options');
  const nav=el('div','segments',el('span','lens'),items);
  nav.setAttribute('role','group');nav.setAttribute('aria-label',label);
  nav.style.setProperty('--count',entries.length);
  for(const [key,name] of entries){
    const b=button(name,()=>onChange(key),'bare');
    b.dataset.key=key;
    items.append(b)
  }
  selectSegment(nav,value);
  return nav
}
function selectSegment(nav,value){
  nav.querySelectorAll('button').forEach((b,i)=>{
    const selected=b.dataset.key===value;
    b.setAttribute('aria-pressed',String(selected));
    if(selected)nav.style.setProperty('--index',i)
  })
}

// 长按以后吞掉浏览器合成的点击。手指开始滚动就取消计时。
function hold(node,action){
  let timer,point,handled=false;
  const cancel=()=>{clearTimeout(timer);point=null};
  const trigger=()=>{cancel();if(node.isConnected&&!node.disabled&&!handled){handled=true;action()}};
  node.addEventListener('pointerdown',e=>{
    cancel();handled=false;if(!e.isPrimary||e.button!==0)return;
    point=e;timer=setTimeout(trigger,510)
  });
  node.addEventListener('pointermove',e=>{
    if(point&&Math.hypot(point.clientX-e.clientX,point.clientY-e.clientY)>9)cancel()
  });
  for(const type of ['pointerup','pointercancel','pointerleave'])node.addEventListener(type,cancel);
  node.addEventListener('contextmenu',e=>{e.preventDefault();trigger()});
  node.addEventListener('click',e=>{
    if(!handled)return;
    handled=false;e.preventDefault();e.stopImmediatePropagation()
  },true)
}
function sheetHandle(panel,close=closeSheet){
  const handle=button('',()=>panel.classList.toggle('full-sheet'),'grip');
  handle.setAttribute('aria-label','展开或收起面板');
  let start,moved=false;
  handle.onpointerdown=e=>{
    if(!e.isPrimary||e.button!==0)return;
    start=e;moved=false;handle.setPointerCapture(e.pointerId)
  };
  handle.onpointermove=e=>{
    if(start?.pointerId!==e.pointerId)return;
    const dy=e.clientY-start.clientY;
    if(!moved&&Math.abs(dy)>7&&Math.abs(dy)>Math.abs(e.clientX-start.clientX))moved=true;
    if(moved)panel.style.translate='0 '+Math.max(-32,dy)+'px'
  };
  function release(e){
    if(start?.pointerId!==e.pointerId)return;
    const delta=e.clientY-start.clientY,offset=panel.style.translate;
    start=null;panel.style.translate='';
    if(!moved)return;
    const full=panel.classList.contains('full-sheet');
    if(e.type==='pointerup'){
      if(delta< -35)panel.classList.add('full-sheet');
      if(delta>55){
        if(panel.classList.contains('full-sheet')&&delta<155)panel.classList.remove('full-sheet');
        else{close();return}
      }
    }
    if(full===panel.classList.contains('full-sheet')&&offset&&prefs.motion&&!matchMedia('(prefers-reduced-motion: reduce)').matches)
      panel.animate([{translate:offset},{translate:'0px 0px'}],{duration:180,easing:'ease-out'})
  }
  handle.onpointerup=handle.onpointercancel=handle.onlostpointercapture=release;
  handle.addEventListener('click',e=>{if(moved){e.stopImmediatePropagation();moved=false}},true);
  return handle
}
function pullRefresh(node,refresh){
  let start;
  node.addEventListener('touchstart',e=>{
    start=node.scrollTop<=0&&e.touches.length===1&&!e.target.closest('.segments,.heat,.chart-scroll,.row-actions,.revealed')?e.touches[0]:null
  },{passive:true});
  node.addEventListener('touchmove',e=>{
    if(!start)return;
    const dx=e.touches[0].clientX-start.clientX,dy=e.touches[0].clientY-start.clientY;
    if(dy< -8||Math.abs(dx)>Math.max(10,dy*.7))start=null
  },{passive:true});
  node.addEventListener('touchend',e=>{
    const end=e.changedTouches[0];
    if(start&&node.scrollTop<=0&&end.clientY-start.clientY>82&&Math.abs(end.clientX-start.clientX)<(end.clientY-start.clientY)*.6)refresh();
    start=null
  },{passive:true});
  node.addEventListener('touchcancel',()=>start=null)
}
function shrinkOnScroll(node){
  let last=0,expand;
  node.addEventListener('scroll',()=>{
    const now=Math.max(0,node.scrollTop),delta=now-last;
    if(Math.abs(delta)>3){
      const target=node===view?$('#bar'):$('#dock');
      target.classList.toggle('mini',delta>0&&now>40&&!target.querySelector('.sliding'));
      last=now;clearTimeout(expand);
      expand=setTimeout(()=>target.classList.remove('mini'),520)
    }
    if(node===$('#list'))liveStatus()
  },{passive:true})
}
function duration(t){
  if(!t?.started)return '运行中';
  const elapsed=Math.max(0,Math.floor(((connected()?Date.now():S.synced)-t.started)/1000));
  return [Math.floor(elapsed/60),elapsed%60].map(n=>String(n).padStart(2,'0')).join(':')
}
function activeThreads(){return [...S.threads.values()].filter(t=>!t.archived&&running(t)&&!t.waiting&&t.title)}
function liveStatus(){
  const live=$('#live');
  if(!S.session||$('#dock').hidden||!prefs.navRunning){live.hidden=true;return}
  const tasks=activeThreads();
  const shown=tasks.find(t=>{
    const item=$('#list [data-clock="'+t.thread+'"]');
    if(!listVisible()||!item)return false;
    const r=item.getBoundingClientRect(),area=$('#list').getBoundingClientRect();
    return r.bottom>area.top&&r.top<area.bottom-72
  });
  live.hidden=!tasks.length||!!shown||S.route==='preferences';
  if(live.hidden)return;
  const t=tasks[Math.floor(Date.now()/5500)%tasks.length];
  live.dataset.thread=t.thread;
  if(live.dataset.label!==threadTitle(t)||live.dataset.count!==String(tasks.length)){
    live.dataset.label=threadTitle(t);live.dataset.count=tasks.length;
    live.replaceChildren(el('i','spin'),span(threadTitle(t)),el('time'),tasks.length>1?el('b','',String(tasks.length)):null)
  }
  live.querySelector('time').textContent=duration(t)
}
function badges(){
  const count=[...S.threads.values()].reduce((n,t)=>n+(t.archived?0:t.waiting||0),0);
  const hot=[...S.quotas.values()].some(q=>q.windows?.some(w=>windowPercent(w)>=80));
  for(const [id,name,on,label] of [['sessions','count',prefs.navPending&&count,String(count)],['usage-tab','warn-dot',hot,'']]){
    const b=$('#'+id);
    b.querySelector('i')?.remove();
    if(on)b.append(el('i',name,label));
    b.setAttribute('aria-label',b.querySelector('span').textContent+(on?(label?'，'+label+' 项等你处理':'，有额度接近上限'):''))
  }
  liveStatus()
}
function bindMobile(){
  bindSlides();
  for(const [id,glyph] of Object.entries({sessions:'chat','work-tab':'folder','usage-tab':'chart',settings:'settings'})){
    const b=$('#'+id);b.replaceChildren(el('div','tab-icon',icon(glyph)),el('span','',b.textContent));
    b.onclick=()=>goPage(b.dataset.route)
  }
  splitLayout.addEventListener('change',layoutPages);
  shrinkOnScroll($('#list'));shrinkOnScroll(view);
  pullRefresh($('#list'),()=>{S.pulled=true;notify('正在同步会话…');connect()});
  $('#live').onclick=()=>selectThread($('#live').dataset.thread);
  hold($('#live'),()=>sheet('运行中',...activeThreads().map(t=>menuItem(threadTitle(t),'chat',()=>{
    closeSheet();selectThread(t.thread)
  },duration(t)))));
  setInterval(()=>{
    if(!S.session||document.hidden||!connected())return;
    for(const n of document.querySelectorAll('[data-clock]'))n.textContent=duration(S.threads.get(n.dataset.clock));
    liveStatus()
  },1000);
  new ResizeObserver(([entry])=>{
    const h=entry.target.offsetHeight;
    if(!h)return;
    const keep=atBottom();
    view.style.setProperty('--composer-height',h+'px');
    if(keep)view.scrollTop=view.scrollHeight
  }).observe($('#bottom'))
}
