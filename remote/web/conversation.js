'use strict';
// 空侧聊先留在本页。首问成功后才出现真实会话，主会话的草稿、附件和审批保持原样。
const draftKey=()=>S.create?'new:'+S.create.project:S.sideDraft?'side:'+S.current:S.current;
const draftExists=id=>{
  const d=S.drafts.get(id);return !!(d?.text||d?.files.length||d?.refs.length)
};
function saveMainView(t){
  $('#side-base')?.remove();
  const base=el('div','',el('h2','ell',t?threadTitle(t):'主会话'));
  base.id='side-base';base.setAttribute('aria-hidden','true');
  if(t&&S.current===t.thread){
    const last=[...S.items.values()].filter(x=>x.kind==='assistant'||x.kind==='user').sort((a,b)=>b.seq-a.seq)[0];
    if(last)base.append(p(excerpt(last.text).slice(0,210)))
  }
  base.onclick=goBack;$('#main').insertBefore(base,$('#stage'))
}
function sideDraft(enable,transfer=false){
  const t=current();if(!t||t.side||t.controlled||!t.turn||!canWrite())return;
  if(S.tab!=='messages')goTab('messages');
  if(enable===S.sideDraft)return;
  closeSheet();closeFind();stopSpeech();
  const main=draft(t.thread),side=draft('side:'+t.thread);
  if(enable&&transfer){
    if(side.refs.length+main.refs.length>8||side.files.length+main.files.length>12){notify('侧聊草稿附件或引用过多，请先整理');return}
    side.refs.push(...main.refs);side.files.push(...main.files);side.guard=main.guard;
    main.text=main.guard='';main.refs=[];main.files=[]
  }
  if(enable){main.pos=view.scrollTop;saveMainView(t)}
  else{$('#side-base')?.remove();$('#stage').classList.remove('full-sheet')}
  S.sideDraft=enable;
  textBox.value=draft().text;renderDraftPreview();$('#commands').hidden=true;
  renderTopic();composer();renderAsk(true);showHistory('open');sizeDraft();
  if(enable)textBox.focus()
}
function closeSideDraft(){sideDraft(false)}
function sideMenu(parent){
  if(!parent)return;
  const children=childrenOf(parent),nodes=[];
  if(canWrite()&&!parent.archived&&!parent.controlled&&parent.turn){
    const saved=draftExists('side:'+parent.thread);
    nodes.push(menuItem(saved?'继续侧聊草稿':'新建侧聊',saved?'edit':'plus',()=>{
      closeSheet();
      if(parent.thread!==S.current)openChat(parent.thread);
      sideDraft(true)
    }))
  }
  if(children.length)nodes.push(el('h3','menu-label','侧聊 · '+children.length));
  for(const child of children){
    const b=menuItem(threadTitle(child),'side',()=>{closeSheet();selectThread(child.thread)},
      child.waiting?'待确认':running(child)?'运行中':child.status===3?'中断':child.unread?'未读':relativeTime(child.updated));
    b.classList.add(urgency(child)||'idle');
    if(child.thread===S.current)b.append(icon('check'));
    nodes.push(b)
  }
  if(parent.thread!==S.current)nodes.push(menuItem('回到主会话','back',()=>{closeSheet();selectThread(parent.thread)}));
  sheet('侧聊',...nodes)
}
function jumpTo(id,seq){
  if(!S.threads.has(id)){notify('来源会话已移除或不在授权范围内');return}
  closeSheet();
  if(id!==S.current){selectThread(id);if(id!==S.current)return}
  else if(S.sideDraft)closeSideDraft();
  if(S.tab!=='messages')goTab('messages');
  if(seq){S.originFocus={id,seq};locateSource()}
}
function locateSource(){
  const focus=S.originFocus;
  if(!focus||focus.id!==S.current||!S.items.size)return;
  const node=view.querySelector('[data-seq="'+focus.seq+'"]');
  if(node){
    S.originFocus=null;
    revealMessage(node);
    node.scrollIntoView({block:'center',behavior:'instant'});
    node.classList.add('targeted');return
  }
  if(S.page>0){
    if(focus.page===S.page)return;
    focus.page=S.page;write({op:'page',thread:S.current,page:S.page-1})
  }else{S.originFocus=null;notify('原回复已不可用，已打开来源会话')}
}
function addQuote(item,toMain=false){
  const t=current(),dest=toMain?S.threads.get(t.source):t;
  if(!dest||dest.archived||!canWrite())return;
  const d=draft(dest.thread);
  if(d.refs.length>=8){notify('最多引用 8 条消息');return}
  if(!d.refs.some(x=>x.thread===t.thread&&x.seq===item.seq&&x.text===item.text)){
    d.refs.push({thread:t.thread,seq:item.seq,title:(t.side?'侧聊 · ':'')+(item.turn?'第 '+item.turn+' 轮':threadTitle(t)),text:item.text});
    if(!d.guard)d.guard=dest.guard
  }
  closeSheet();
  if(toMain){selectThread(dest.thread);notify('已引用到主会话草稿')}
  composer();
  if(!dest.ask)textBox.focus()
}
function renderQuotes(d){
  const node=$('#quoted');node.hidden=!d.refs.length;
  node.replaceChildren(...d.refs.map(ref=>{
    const b=button('',()=>jumpTo(ref.thread,ref.seq),'ref-text','quote');
    b.append(grow(span(ref.title),span(ref.text)));
    return el('div','ref',b,actionIcon('移除引用','close',()=>{d.refs=d.refs.filter(x=>x!==ref);composer()}))
  }))
}
function canFork(t){return canWrite()&&t?.turn&&!t.side&&!t.archived&&!t.controlled}
function forkDialog(item){
  const t=current();
  if(!canFork(t)||!item.fork||item.past||S.items.get(item.seq)!==item)return;
  const name=Array.from(threadTitle(t)).slice(0,90).join('')+' · 分叉';
  if(dispatch({op:'fork',seq:item.seq,text:name,guard:t.guard}))closeSheet()
}
function translateItem(t,item){
  if(t!==current()||item.past)return;
  const language=S.language||'zh-CN',key={thread:t.thread,seq:item.seq,choice:language};
  const jobs=t.translations||=new Map();
  const previous=jobs.get(item.seq);
  if(previous&&previous.state!=='error'){
    if(['waiting','running'].includes(previous.state))dispatch({op:'translate',...key,intent:'stop'});
    jobs.delete(item.seq);write({op:'translation',...key,intent:'close'})
  }else{
    if(!dispatch({op:'translate',...key},{translation:item.seq}))return;
    jobs.set(item.seq,{state:'waiting'});
    write({op:'translation',...key})
  }
  showHistory()
}
function translated(v){
  const t=S.threads.get(v.thread);
  if(!t?.translations?.has(v.seq)||v.language!==S.language||v.translation.state==='none')return;
  t.translations.set(v.seq,v.translation);
  if(t===current())showHistory()
}
function translationBlock(tr){
  const body=el('div','translation');
  if(tr.state==='error')body.append(el('small','danger','翻译失败，点翻译图标重试'));
  else{
    body.append(el('small','',tr.state==='done'?'译文':'正在翻译…'));
    if(tr.text)body.append(renderBody(tr.text));
    if(tr.cut)body.append(p('回复较长，只翻译了开头部分。'))
  }
  return body
}
function revertDialog(t,turn,fresh){
  const guard=t.guard,thread=t.thread;
  const prompt=S.items.get(S.turns[turn-1]);
  if(!prompt){
    if(S.page>0){write({op:'page',page:S.page-1,thread});notify('正在加载本轮提问，请再点一次')}
    else notify('找不到本轮提问，请重新打开会话');
    return
  }
  const apply=choice=>{
    const d=draft(thread);
    if(t!==current()||t.guard!==guard||running(t)){closeSheet();notify('会话已更新，请重新核对');return}
    const back=prompt.text;
    const done=()=>{
      d.text=[back,d.text].filter(Boolean).join('\n\n');d.guard='';
      if(draftKey()===thread){textBox.value=d.text;sizeDraft();composer();renderDraftPreview();textBox.focus({preventScroll:true})}
    };
    if(dispatch({op:'revert',thread,turn,choice,guard,intent:fresh?'fresh':''},{done}))closeSheet()
  };
  sheet('回退到这里？',p('对话和文件将回到第 '+turn+' 轮开始前。该轮及之后的消息会被删除，该轮提问会回到输入框。'),
    fresh?hint('当前模型需要重新开始会话，下一条消息会带上保留的历史。'):null,
    button('回退',()=>apply('restore'),'danger'),button('保留文件',()=>apply('keep')),button('取消',closeSheet,'bare'))
}
function replyActions(item){
  const t=current(),tools=el('div','tools'),turn=item.turn;
  const writeable=canWrite()&&!t.archived&&!t.controlled;
  const text=item.kind==='assistant'&&!!item.text&&item.complete;
  if(item.past)return tools;
  function add(label,symbol,run){
    const b=actionIcon(label,symbol,run);
    hold(b,()=>notify(label));tools.append(b);return b
  }
  if(text){
    const copy=add('复制','replyCopy',async()=>{
      if(await copyText(item.text)){
        copy.replaceChildren(icon('replyCheck'));
        setTimeout(()=>copy.replaceChildren(icon('replyCopy')),1500)
      }
    });
    if(canFork(t)&&item.fork)add('从这条回复分叉','replyFork',()=>forkDialog(item));
    if(writeable){
      const tr=t.translations?.get(item.seq),busy=['waiting','running'].includes(tr?.state);
      const translate=add(busy?'停止翻译':tr?.state==='error'?'重试翻译':'翻译',busy?'replyStop':'translate',()=>translateItem(t,item));
      if(tr)translate.classList.add(tr.state==='error'?'danger':'lit');
      if(t.side&&S.threads.has(t.source))add('引用到主会话','quote',()=>addQuote(item,true))
    }
  }
  if(turn&&turn<=t.turn&&!t.side){
    add('查看第 '+turn+' 轮的更改','replyChanges',()=>goTab('changes',false,turn));
    if(writeable&&t.rollback&&!t.reverting&&!running(t)&&!t.waiting&&!t.queued&&!t.queue?.length){
      const fresh=!(t.rollback&1)||!!t.handoff&&turn-1<=t.handoff;
      add(fresh?'回到这里（重新开始会话）':'回退到第 '+turn+' 轮开始前','revert',()=>revertDialog(t,turn,fresh))
    }
    if(text&&writeable){
      const reply=add('回复这条回答','reply',()=>addQuote(item));
      reply.disabled=!!t.ask;reply.classList.add('quote-reply')
    }
  }
  if(prefs.readAloud&&window.speechSynthesis&&text)add('朗读回复','speaker',()=>speakReply(item.text));
  if(item.completedAt){
    const at=new Date(item.completedAt*1000);
    const time=el('time','',at.toLocaleTimeString('zh-CN',{hour:'2-digit',minute:'2-digit',hour12:false}));
    time.title=at.toLocaleString('zh-CN');time.dateTime=at.toISOString();hold(time,()=>notify(time.title));tools.append(time)
  }
  return tools
}
function bindQuoteSelection(){
  document.addEventListener('selectionchange',()=>{
    $('#quote-selection')?.remove();
    const selection=window.getSelection(),t=current();
    if(!selection?.rangeCount||selection.isCollapsed||!t||!canWrite()||t.ask||t.controlled||t.archived||S.sideDraft||S.route!=='chat')return;
    const range=selection.getRangeAt(0),from=range.startContainer;
    const article=(from.nodeType===1?from:from.parentElement)?.closest('#messages .assistant:not(.past)');
    if(!article?.querySelector('.body')?.contains(range.endContainer))return;
    const item=S.items.get(Number(article.dataset.seq)),text=selection.toString().trim();
    if(!item||!text)return;
    const b=button('引用到输入框',()=>{
      if(t===current())addQuote({...item,text});
      selection.removeAllRanges();b.remove()
    },'glass thick','quote');
    b.id='quote-selection';b.onpointerdown=e=>e.preventDefault();
    const r=range.getBoundingClientRect();document.body.append(b);
    b.style.left=Math.max(8,Math.min(r.left,innerWidth-b.offsetWidth-8))+'px';
    b.style.top=Math.min(r.bottom+6,innerHeight-b.offsetHeight-12)+'px'
  });
  view.addEventListener('scroll',()=>$('#quote-selection')?.remove(),{passive:true})
}
function threadInfo(t){
  const nodes=[row(providerMark(t.agent),grow(threadTitle(t))),p(S.host.label+' · '+(t.worktree||project()?.path)),t.branch?p('分支 · '+t.branch):null];
  const state=optionsOf(t);
  const model=menuItem('模型','agent',changeModel,[state.short,state.effort].filter(Boolean).join(' · '));
  model.disabled=!canWrite()||t.archived||t.controlled;
  nodes.push(model);
  if(state.fields.mode){
    const mode=menuItem('权限模式','shield',()=>openOptions(t,'mode',mode),permissionInfo(state.chosen('mode')||{value:state.fields.mode.value})[1]);
    mode.disabled=model.disabled||flatOptions(state.fields.mode).length<=1;
    nodes.push(mode)
  }
  if(t.context)nodes.push(row(grow('上下文用量'),p(countText(t.used)+' / '+countText(t.context))));
  if(t.source)nodes.push(menuItem('返回来源会话','fork',()=>jumpTo(t.source,t.detached?0:t.sourceSeq),t.sourceTitle));
  if(canWrite()&&!t.archived&&!t.controlled)nodes.push(menuItem('重命名','edit',()=>renameThread(t)));
  sheet('会话信息',...nodes)
}
function renameThread(t){
  const name=input('会话名称',threadTitle(t));name.maxLength=90;
  sheet('重命名会话',name,button('保存',()=>{
    if(name.value.trim()&&dispatch({op:'rename',thread:t.thread,text:name.value.trim()}))closeSheet()
  },'primary'));
  name.select()
}
function markThread(t,op,seq){
  const prop={pin:'pinned',archive:'archived',snooze:'snoozed'}[op];
  const previous=Number(t[prop]||0);
  const label={pin:seq?'已置顶':'已取消置顶',archive:seq?'已归档':'已取消归档',snooze:seq?'已稍后提醒':'已放回列表'}[op];
  const undo=()=>{
    const current=S.threads.get(t.thread);
    if(!current||Number(current[prop]||0)!==seq){notify('会话状态已变化');return}
    dispatch({op,thread:t.thread,seq:previous})
  };
  if(dispatch({op,thread:t.thread,seq},{done:()=>notify(label+'「'+threadTitle(t)+'」',undo)}))closeSheet()
}
function togglePin(t){
  if(!t.pinned||!prefs.confirmUnpin||confirm('取消置顶这个会话？'))markThread(t,'pin',t.pinned?0:1)
}
function snoozeOptions(t){
  const tomorrow=new Date();tomorrow.setDate(tomorrow.getDate()+1);tomorrow.setHours(9,0,0,0);
  return [['1 小时后再提醒',Date.now()+36e5],['明天上午再提醒',+tomorrow]].map(([label,at])=>
    menuItem(label,'clock',()=>markThread(t,'snooze',Math.round(at/1000))))
}
function remindLater(t){sheet('稍后处理',...snoozeOptions(t))}
function archiveThread(t){
  if(!prefs.confirmArchive){markThread(t,'archive',1);return}
  sheet('归档会话',p('关联侧聊会一起归档，独立分叉保留。'),button('确认归档',()=>markThread(t,'archive',1),'primary'))
}
function deleteThread(t){
  const sides=childrenOf(t),guard=t.guard;
  const box=Object.assign(el('input'),{type:'checkbox'});
  const busy=[t,...sides].some(c=>running(c)||c.waiting||c.queued||c.queue?.length);
  const remove=button('删除会话',()=>{
    if(dispatch({op:'deleteThread',thread:t.thread,intent:'confirm',seq:sides.length,choice:box.checked?'worktree':'',guard}))closeSheet()
  },'danger');
  remove.disabled=busy;
  sheet('删除这个会话？',p('将永久删除「'+threadTitle(t)+'」'+(sides.length?'和 '+sides.length+' 条侧聊':'')+'，此操作无法撤销。'),
    busy?hint('请先结束运行中的任务并清空队列。'):null,
    t.canDeleteTree?el('label','choice',box,grow('同时删除它的工作树',p('未提交的更改和忽略的文件也将删除，分支保留。'))):null,
    remove,button('取消',closeSheet,'bare'))
}
function threadMenu(t){
  if(!t)return;
  const id=t.thread,here=id===S.current&&S.route==='chat',actions=[];
  const act=(name,symbol,fn,info)=>actions.push(menuItem(name,symbol,fn,info));
  const submit=(op,extra={})=>{if(dispatch({op,thread:id,...extra}))closeSheet()};
  if(!here)act('打开会话','thread',()=>{closeSheet();selectThread(id)});
  if(here){
    act('会话信息','info',()=>threadInfo(t));
    if(!t.side&&canWrite()&&!t.controlled&&!t.archived)act('新侧聊','side',()=>{
      if(!t.turn){notify('先发送第一条消息，再开侧聊');return}
      sideDraft(true)
    });
    act('查看改动','changes',()=>{closeSheet();goTab('changes')});
    act('文件','folder',()=>{closeSheet();goTab('files')});
    if(S.session.terminalView)act('终端','terminal',()=>{closeSheet();goTab('term')})
  }
  if(here)act('在会话中查找','search',()=>{closeSheet();findMessage()});
  if(t.source&&S.threads.has(t.source))act('返回来源会话','back',()=>jumpTo(t.source,t.sourceSeq),t.sourceTitle);
  if(!t.side&&!t.controlled&&t.turn&&childrenOf(t).length)act('侧聊','side',()=>sideMenu(t),String(childrenOf(t).length||''));
  if(t.side&&here&&canWrite()&&S.threads.has(t.source)){
    const last=[...S.items.values()].filter(i=>i.kind==='assistant'&&i.text&&i.status!==2).sort((a,b)=>b.seq-a.seq)[0];
    if(last)act('引用到主会话','quote',()=>addQuote(last,true))
  }
  const forks=childrenOf(t,false);
  if(forks.length)act('已创建的分叉','fork',()=>sheet('已创建的分叉',...forks.map(c=>menuItem(threadTitle(c),'fork',()=>{
    closeSheet();selectThread(c.thread)
  },'第 '+c.sourceTurn+' 轮'))),String(forks.length));
  if(here&&canFork(t)&&!S.sideDraft){
    const last=[...S.items.values()].filter(x=>x.fork).sort((a,b)=>b.seq-a.seq)[0];
    if(last)act('从最近回复分叉','fork',()=>forkDialog(last))
  }
  if(canWrite()&&!t.archived&&!t.controlled){
    if(!t.side){
      act(t.pinned?'取消置顶':'置顶','pin',()=>togglePin(t));
      if(snoozed(t))act('现在放回列表','clock',()=>markThread(t,'snooze',0));
      else actions.push(...snoozeOptions(t));
      act('重命名','edit',()=>renameThread(t));
      act('归档','archive',()=>archiveThread(t));
      act('删除会话','trash',()=>deleteThread(t));actions.at(-1).classList.add('danger')
    }else if(!running(t)&&!t.waiting&&!t.queued){
      act('删除侧聊','trash',()=>sheet('删除侧聊',p('将永久删除「'+threadTitle(t)+'」及其记录，主会话保留。'),
        button('确认删除侧聊',()=>submit('deleteSide'),'danger')));
      actions.at(-1).classList.add('danger')
    }
  }
  if(canWrite()&&t.archived&&!t.side)act('取消归档','restore',()=>markThread(t,'archive',0));
  if(here&&canWrite()&&!t.archived&&!t.controlled&&!S.sideDraft)act('选择模型','agent',changeModel);
  if(here&&canWrite())act('新建会话','plus',()=>createThread(t.project));
  if(here)act('设置','settings',()=>{closeSheet();openSettings()});
  sheet(threadTitle(t),...actions);
  if(!here)previewLastReply(t)
}
async function previewLastReply(t){
  if(!t.items)return;
  const sheetBody=$('#sheet>.stack');
  try{
    const result=await request('threads/'+t.thread+'/items?page='+Math.floor((t.items-1)/64));
    if(!sheetBody?.isConnected)return;
    const last=result.items?.findLast(x=>x.kind==='assistant'&&x.text&&!x.past&&(x.fork||x.legacy));
    if(last)sheetBody.firstElementChild.after(el('div','excerpt',excerpt(last.text).slice(0,180)))
  }catch{/* 无法预览不影响菜单操作。 */}
}
function editQueued(t,item){
  const d=draft(t.thread);
  if(!d.edit)d.saved={text:d.text,refs:d.refs,files:d.files,guard:d.guard};
  d.edit=item.id;d.text=item.text;d.files=[];d.refs=[];d.guard=t.guard;
  textBox.value=item.text;composer();sizeDraft();renderDraftPreview();textBox.focus()
}
function finishEdit(t,d){
  Object.assign(d,d.saved);delete d.edit;delete d.saved;
  if(t.thread===draftKey()){textBox.value=d.text;sizeDraft();renderDraftPreview();composer()}
}
function saveQueuedEdit(t,d){
  if(!d.text.trim())return;
  dispatch({op:'queue.edit',thread:t.thread,seq:d.edit,text:d.text},{done:()=>{if(d.edit)finishEdit(t,d)}})
}
function renderQueue(t){
  const box=$('#queue'),items=t.queue||[],d=draft();
  if(d.edit&&!items.some(x=>x.id===d.edit)){
    const unsaved=d.text;
    Object.assign(d,d.saved);delete d.edit;delete d.saved;
    d.text=[d.text,unsaved].filter(Boolean).join('\n');
    textBox.value=d.text;sizeDraft();notify('排队消息已变化，编辑内容已保留在草稿中')
  }
  box.hidden=!items.length||S.sideDraft;
  if(box.hidden){box.replaceChildren();return}
  const action=(op,item)=>dispatch({op:'queue.'+op,thread:t.thread,seq:item?.id||0});
  if(d.edit){
    box.replaceChildren(el('div','queue-head glass thick',grow('编辑排队消息'),button('取消编辑',()=>finishEdit(t,d),'bare')));
    return
  }
  const open=!!t.showQueue,canManage=canWrite()&&!t.archived&&!t.controlled;
  const pill=button('排队',()=>{t.showQueue=!open;renderQueue(t)},'glass thick queue-pill','list');
  pill.setAttribute('aria-label','排队 '+items.length+' 条'+(t.held?'，已暂停':''));
  pill.setAttribute('aria-expanded',String(open));
  pill.append(el('b','',String(items.length)));
  if(t.held)pill.append(el('span','warn','已暂停'));
  pill.append(icon('down'));
  pill.onpointerdown=e=>e.preventDefault();
  if(!open){box.replaceChildren(pill);return}
  const list=el('div','queue-list glass thick scroll');
  if(t.held)list.append(el('div','queue-head',grow('上一轮停止或出错，队列已暂停'),canManage?button('继续',()=>action('resume'),'bare'):null));
  for(const [index,item] of items.entries()){
    const line=row(el('small','',String(index+1)),grow(item.text));
    if(canManage){
      line.append(actionIcon('编辑','edit',()=>editQueued(t,item)),
        actionIcon('删除','trash',()=>action('remove',item)),
        button('立即发送',()=>action('now',item),'now'))
    }
    list.append(line)
  }
  const offset=box.querySelector('.queue-list')?.scrollTop||0;
  box.replaceChildren(list,pill);
  list.scrollTop=offset
}
function requestOptions(t){
  if(connected()&&t&&(t.next||t.agent))write({op:'models',thread:t.thread,agent:t.next||t.agent})
}
function renderConfig(t,ready){
  renderOptionBar(t,$('#model'),$('#config'),ready&&!S.sideDraft);
  $('#speak').hidden=!prefs.voice||!speechAPI||!canWrite();
  $('#speak').disabled=!ready;
}
function renderCommands(){
  const node=$('#commands'),q=textBox.value;
  node.hidden=true;node.replaceChildren();
  if(root()&&fileSuggestions(textBox,node,root()))return;
  if(!/^\/[a-z]*$/i.test(q)||S.sideDraft)return;
  const commands=[
    ['side','侧聊','独立追问，不打断主任务',()=>{textBox.value='/side ';textBox.dispatchEvent(new Event('input'));textBox.focus()}],
    ['btw','侧聊','与 /side 相同',()=>{textBox.value='/btw ';textBox.dispatchEvent(new Event('input'));textBox.focus()}],
    ['fork','分叉','从最近一条已完成回复开始',()=>{
      const last=[...S.items.values()].filter(x=>x.fork).sort((a,b)=>b.seq-a.seq)[0];
      if(last)forkDialog(last)
    }],
    ['model','模型','选择模型与思考程度',changeModel],
    ['files','文件','浏览当前工作目录',()=>goTab('files')],
    ['diff','改动','查看 Git 改动',()=>goTab('changes')],
    ['terminal','终端','打开主机终端',()=>goTab('term')],
    ['new','新建会话','使用当前项目',()=>createThread(current().project)]
  ];
  for(const [id,name,desc,run] of commands){
    if(!('/'+id).startsWith(q.toLowerCase()))continue;
    if(S.create&&id!=='model')continue;
    if(['side','btw','fork'].includes(id)&&!canFork(current()))continue;
    if(id==='fork'&&![...S.items.values()].some(x=>x.fork))continue;
    const btn=menuItem('/'+id+'　'+name,'command',()=>{
      node.hidden=true;draft().text=textBox.value='';sizeDraft();composer();run()
    },desc);
    node.append(btn)
  }
  node.hidden=!node.children.length
}
let findIndex=0,findMatches=[];
function findMessage(){
  if(S.tab!=='messages')goTab('messages');
  const node=$('#find-message'),query=input('查找会话内容');
  query.type='search';query.setAttribute('aria-label','查找会话内容');
  const next=by=>{if(findMatches.length){findIndex=(findIndex+by+findMatches.length)%findMatches.length;refreshFind(true)}};
  node.replaceChildren(icon('search'),query,el('small',''),
    actionIcon('上一个','back',()=>next(-1)),actionIcon('下一个','next',()=>next(1)),actionIcon('结束查找','close',closeFind));
  node.hidden=false;
  query.oninput=()=>{findIndex=0;refreshFind(true)};
  query.onkeydown=e=>{if(e.key==='Enter'&&!e.isComposing){e.preventDefault();next(e.shiftKey?-1:1)}};
  query.focus()
}
function refreshFind(move=false){
  const box=$('#find-message');if(box.hidden)return;
  const q=box.querySelector('input').value.trim().toLowerCase();
  findMatches=[];
  for(const node of view.querySelectorAll('article')){
    const item=S.items.get(+node.dataset.seq),text=item?.kind==='tool'?item.title:item?.text;
    const hit=!!(q&&text?.toLowerCase().includes(q));
    node.classList.toggle('match',hit);node.classList.remove('match-now');
    if(hit)findMatches.push(node)
  }
  if(findIndex>=findMatches.length)findIndex=0;
  const current=findMatches[findIndex];
  box.querySelector('small').textContent=q?(current?findIndex+1:0)+'/'+findMatches.length:'';
  if(current){current.classList.add('match-now');if(move){revealMessage(current);current.scrollIntoView({block:'center'})}}
}
function closeFind(){
  $('#find-message').hidden=true;$('#find-message').replaceChildren();
  for(const node of findMatches)node.classList.remove('match','match-now');
  findMatches=[];findIndex=0
}
const speechAPI=window.SpeechRecognition||window.webkitSpeechRecognition;
let speechInput;
function stopSpeech(){
  if(speechInput){const s=speechInput;speechInput=null;s.abort()}
  document.querySelectorAll('#speak,#new-speak').forEach(b=>b.classList.remove('recording'))
}
function toggleSpeech(target=textBox,mic=$('#speak')){
  if(speechInput){speechInput.stop();return}
  if(!speechAPI||!canWrite())return;
  const key=draftKey(),scope=S.scope,s=new speechAPI();
  s.lang=prefs.language==='auto'?navigator.language:prefs.language;
  s.onresult=e=>{
    if(s!==speechInput||key!==draftKey()||S.scope!==scope||!target.isConnected)return;
    const text=e.results[0][0].transcript;
    target.setRangeText(text,target.selectionStart,target.selectionEnd,'end');
    target.dispatchEvent(new Event('input'))
  };
  s.onerror=e=>{if(s===speechInput&&e.error!=='aborted')notify('无法识别语音，请检查浏览器的麦克风权限')};
  s.onend=()=>{if(s===speechInput){speechInput=null;mic.classList.remove('recording')}};
  s.start();speechInput=s;mic.classList.add('recording')
}

function renderDraftPreview(){
  const box=$('#draft-preview');
  const text=textBox.value;
  box.hidden=!prefs.preview||!/(^|\n)(?:#{1,6} |[-*] |> |\x60{3})|\*\*.+\*\*|\x60.+\x60/.test(text);
  box.replaceChildren();
  if(!box.hidden)box.append(renderMarkdown(text))
}
function announceThread(t,old){
  if(!S.online||!t.title||!old||t.archived)return;
  const message=t.waiting&&!old.waiting?'等待确认':t.status===3&&old.status!==3?'会话已中断':
    running(old)&&!running(t)&&t.turn?'本轮已完成':'';
  if(!message)return;
  if(t.thread===S.current)$('#read-status').textContent=message;
  if(t.thread===S.current&&!document.hidden&&S.route==='chat')return;
  const enabled=t.waiting?prefs.notifyWaiting:t.status===3?prefs.notifyFailed:prefs.notifyDone;
  if(!enabled)return;
  if(prefs.inApp&&!document.hidden)notify(threadTitle(t)+' · '+message);
  if(document.hidden&&window.Notification?.permission==='granted'&&prefs.alerts){
    try{
      const id=t.thread,scope=S.scope;
      const note=new Notification('RCode · '+message,{body:threadTitle(t),tag:'rcode-'+id,icon:'/icon.png'});
      note.onclick=()=>{note.close();if(scope===S.scope&&S.threads.has(id)){window.focus();selectThread(id)}}
    }catch{/* 浏览器可能只允许由系统推送通知。 */}
  }
}
function speakReply(text){
  if(!window.speechSynthesis)return;
  if(speechSynthesis.speaking){speechSynthesis.cancel();return}
  const voice=new SpeechSynthesisUtterance(text);
  if(prefs.language!=='auto')voice.lang=prefs.language;
  speechSynthesis.speak(voice)
}
