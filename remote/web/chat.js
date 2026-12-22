'use strict';
const textBox=$('#draft'),view=$('#messages');
const running=t=>[1,2].includes(t?.status);
const draft=(id=draftKey())=>{
  if(!S.drafts.has(id))S.drafts.set(id,{text:'',refs:[],files:[],guard:'',pos:null});
  return S.drafts.get(id)
};
const agentName=id=>S.agents.find(a=>a.id===id)?.name||id||'未选择模型';
const formatTime=s=>{
  const t=new Date(s*1000),today=new Date();
  return t.toDateString()===today.toDateString()?t.toLocaleTimeString([],{hour:'2-digit',minute:'2-digit',hour12:false}):t.toLocaleDateString([],{month:'short',day:'numeric'})
};
let rerender=0;
function schedule(){
  if(!S.online||rerender)return;
  rerender=requestAnimationFrame(()=>{
    rerender=0;
    if(listVisible()){renderProjects();renderList()}else badges();
    if(S.create){if(!project())home();else{chooseInitialModel(S.create);composer()}return}
    if(S.route==='work'&&S.workProject&&!project()){home();return}
    if(!S.current)return;
    if(!current()){home();return}
    renderTopic();composer();renderAsk()
  })
}
function eventFromHost(v){
  if(v.op==='preferences'){receivePreferences(v);return}
  if(v.op==='usage'||v.op==='quota'){usageEvent(v);return}
  if(v.op==='translation'){translated(v);return}
  if(v.op==='search'){searched(v);return}
  if(v.op==='ack'){receipt(v);return}
  if(v.op==='decision'){
    const t=S.threads.get(v.thread);
    if(t){
      t.decision=v.device+' · '+v.result;
      if(S.current===v.thread){decisionNotice(t,v);showHistory()}
    }
    return
  }
  if(['terminal','terminal-gone','exit','lease','released','changes','turnDiff','terminals'].includes(v.op)){workspaceEvent(v);return}
  if(['item','append','page','index','truncate'].includes(v.op)){
    if(v.thread===S.current)historyEvent(v);
    return
  }
  if(v.op==='resourceError'){
    if(v.thread===root()&&S.tab==='changes')showChanges({failed:true,files:[]});
    return
  }
  if(v.op==='project')S.projects.set(v.project,v);
  if(v.op==='removeProject'){
    S.projects.delete(v.project);
    for(const [id,t] of S.threads)if(t.project===v.project)S.threads.delete(id);
  }
  if(v.op==='removeThread'){
    for(const key of [v.thread,'side:'+v.thread]){
      const d=S.drafts.get(key);
      d?.files.forEach(releaseFile);d?.saved?.files.forEach(releaseFile)
    }
    const old=S.threads.get(v.thread);
    S.threads.delete(v.thread);S.drafts.delete(v.thread);S.drafts.delete('side:'+v.thread);
    if(v.thread===S.current&&old?.side&&S.threads.has(old.source))openChat(old.source)
  }
  if(v.op==='agents'){
    S.agents=v.agents||[];
    const enabled=new Set(S.agents.filter(a=>a.available).map(a=>a.id));
    for(const store of [S.models,S.quotas])for(const id of store.keys())if(!enabled.has(id))store.delete(id);
    if(S.online)loadQuotas();
    if(S.create&&!enabled.has(S.create.agent))chooseInitialModel(S.create);
    if(activeOptions){
      for(const id of activeOptions.fetched)if(!enabled.has(id))activeOptions.fetched.delete(id);
      refreshPicker()
    }
    if(S.route==='usage'&&usage.section==='quota')renderUsage();
    if(S.route==='chat')composer()
  }
  if(v.op==='models')receiveModels(v);
  if(['thread','status','summary','state','next','queue','marks','checkpoints','context'].includes(v.op)){
    const t=S.threads.get(v.thread)||{thread:v.thread};
    const before=t.title?{status:t.status,waiting:t.waiting}:null;
    if(v.op==='context'){t.used=v.used;t.context=v.context}
    if(v.op==='checkpoints'){t.rollback=v.rollback;t.handoff=v.handoff;if(t===current())showHistory()}
    if(v.op==='thread'){
      for(const key of ['source','sourceSeq','sourceTurn','sourceTitle','controlled','detached'])delete t[key];
      Object.assign(t,v)
    }
    if(v.op==='marks'){
      Object.assign(t,{pinned:v.pinned,archived:v.archived,snoozed:v.snoozed,previousAgents:v.previousAgents||[]});
      if(v.archived&&S.current===t.thread&&S.online)home();
    }
    if(v.op==='state'){
      const changed=(t.next||t.agent)!==v.agent;
      t.guard=v.guard;t.canSteer=v.canSteer;t.canDeleteTree=v.canDeleteTree;t.reverting=v.reverting;t.next=v.agent;t.nextModel=v.model;t.status=v.status;t.turn=v.turn;t.queued=v.queued;
      if(changed){t.catalog=null;t.activeModel='';if(t.thread===S.current)requestOptions(t)}
      updatePickerState(t);
    }
    if(v.op==='next'){t.next=v.agent;t.nextModel=v.model;t.activeModel='';t.catalog=null;if(v.thread===S.current)requestOptions(t)}
    if(v.op==='status'){t.status=v.status;t.error=v.error;if(S.current===v.thread&&S.online)showHistory()}
    if(v.op==='summary'){
      if(v.ask&&v.ask.seq!==t.ask?.seq)t.decision='';
      t.ask=v.ask;t.asks=v.ask?[v.ask,...v.moreAsks||[]]:[];t.waiting=v.waiting;t.unread=v.unread;t.turn=v.turn;
      t.started=v.started;t.result=v.result;t.items=v.items;
    }
    if(v.op==='queue'){
      t.queue=v.messages||[];t.held=v.held;
      if(!t.queue.length)t.showQueue=false;
      if(S.current===v.thread&&S.online)showHistory()
    }
    S.threads.set(v.thread,t);announceThread(t,before);
    if(v.op==='thread'&&S.openAfter===v.thread){S.openAfter=null;openChat(v.thread)}
  }
  schedule()
}
function message(item){
  const n=el('article','message '+item.kind);
  n.dataset.seq=item.seq;
  if((item.kind==='info'||item.kind==='error')&&item.text?.startsWith('\x01core-')){
    n.append(el('span','',item.text.includes('core-stopped')?'已停止':item.kind==='error'?'此轮未能完成，请在工作主机查看详情。':'会话状态已更新'));return n
  }
  if(item.kind==='origin'){
    n.append(icon('fork'),span('从这里开始分叉'));return n
  }
  if(item.past)n.classList.add('past');
  if(item.kind==='visual'){n.dataset.visual=item.visual.attachmentId;return n}
  if(item.kind==='tool'){
    toolStep(n,item);return n
  }
  if(item.kind==='plan'){
    let text=item.text;try{const list=JSON.parse(text);if(Array.isArray(list))text=list.map(v=>(v.status==='completed'?'✓ ':'· ')+v.content).join('\n')}catch{}
    n.append(el('details','',el('summary','','工作计划'),el('div','body',text)));return n
  }
  const body=renderBody(item.text,item);
  if(item.kind==='user'&&item.attachments?.length)appendSentAttachments(n,item,body);
  else n.append(body);
  if(item.complete&&!item.past){
    n.append(replyActions(item));
    const tr=current().translations?.get(item.seq);
    if(tr)n.append(translationBlock(tr))
  }
  return n
}
const atBottom=()=>view.scrollHeight-view.clientHeight-view.scrollTop<72;
let frame=0,scrollMode='';
function showHistory(mode=''){
  if(mode)scrollMode=mode;
  if(frame)return;
  frame=requestAnimationFrame(()=>{
    frame=0;
    if(!current())return;
    if(S.sideDraft){
      const intro=el('div','intro',icon('side'),title('新侧聊'),p('保留主会话上下文，单独追问。回答可以引用回主会话。'));
      view.replaceChildren(intro);$('#latest').hidden=true;scrollMode='';return
    }
    const keep=atBottom(),top=view.scrollTop,old=view.scrollHeight;
    const frag=document.createDocumentFragment();
    if(S.page>0)frag.append(button('加载更早的消息',()=>write({op:'page',page:S.page-1,thread:S.current}),'bare full'));
    const items=[...S.items.values()].sort((a,b)=>a.seq-b.seq);
    let turn=S.turns.findLastIndex(seq=>seq<=items[0]?.seq)+1;
    const ends=new Map();
    for(const x of items){
      if(x.kind==='user'&&!x.past&&!x.steer)turn=S.turns.indexOf(x.seq)+1;
      x.turn=turn;x.complete=false;x.extra=false;
      if(!turn||x.past||x.kind==='origin'||x.kind==='user')continue;
      const previous=ends.get(turn);
      if(previous?.kind!=='assistant'||x.kind==='assistant'||!previous.fork)ends.set(turn,x)
    }
    for(const [turn,x] of ends){
      if(running(current())&&turn===current().turn)continue;
      if(x.kind==='assistant'&&x.text&&(x.fork||x.legacy)){
        x.complete=true;
        if(x.legacy)x.fork=true
      }else x.extra=true
    }
    appendHistory(frag,items.filter(x=>x.kind!=='origin'||!current()?.side));
    if(!S.items.size)frag.append(blank(running(current())?'正在等待回复…':'发送一条消息开始对话'));
    if(current().decision)frag.append(el('p','muted','审批结果 · '+current().decision));
    if(running(current())&&!current().ask&&!frag.querySelector('.work-title.live'))frag.append(el('div','working',el('i',''),span('正在工作…')));
    replaceMessages(frag);
    if(scrollMode==='history')view.scrollTop=top+view.scrollHeight-old;
    else if(scrollMode==='open'&&draft().pos!=null){view.scrollTop=draft().pos;draft().pos=null}
    else if(scrollMode==='open'||keep&&prefs.follow)view.scrollTop=view.scrollHeight;
    else view.scrollTop=top;
    scrollMode='';$('#latest').hidden=atBottom();locateSource();refreshFind()
  })
}
function historyEvent(v){
  if(v.op==='index'){
    const first=!S.items.size;
    S.turns=v.turns||[];
    S.total=v.count;S.page=Math.max(0,Math.ceil(v.count/64)-1);S.version=Number(v.version);
    if(v.count)write({op:'page',thread:S.current,page:S.page});
    else showHistory(first?'open':'');
    return
  }
  if(v.op==='page'){
    const earlier=v.page<S.page;
    const first=!S.items.size;
    S.page=Math.min(v.page,S.page);
    for(const x of v.items)S.items.set(x.seq,x);
    showHistory(earlier?'history':first?'open':'');return
  }
  if(v.op==='truncate'){
    S.turns=S.turns.filter(seq=>seq<v.seq);
    for(const seq of S.items.keys())if(seq>=v.seq)S.items.delete(seq);
    current().translations?.clear();
    current().workOpen?.clear();
  }
  if(v.op==='item'){
    if(v.item.kind==='user'&&!v.item.steer&&v.item.seq>(S.turns.at(-1)||0))S.turns.push(v.item.seq);
    S.items.set(v.item.seq,v.item)
  }
  if(!atBottom()&&!['page','truncate'].includes(v.op))$('#latest').classList.add('fresh');
  if(v.op==='append'){
    const x=S.items.get(v.seq);
    if(x)x.text+=v.text;
    else write({op:'page',thread:S.current,page:Math.max(0,Math.ceil(S.total/64)-1)})
  }
  showHistory()
}
function pendingKey(){return 'rcode.receipts.'+S.scope}
function keepPending(){storage('sessionStorage',pendingKey(),JSON.stringify([...S.pending.keys()]))}
function restorePending(){
  try{
    for(const id of JSON.parse(storage('sessionStorage',pendingKey())||'[]')){
      if(typeof id==='string'&&/^[a-f0-9]{32}$/.test(id)&&!S.pending.has(id))S.pending.set(id,{})
    }
  }catch{}
}
function dispatch(v,meta={}){
  if(!canWrite()||!connected()){notify('当前无法操作。草稿仍保留在此页面。');return false}
  const id=randomID(),thread=v.thread??S.current;
  if([...S.pending.values()].some(x=>x.thread===thread&&x.op===v.op))return false;
  const guard=v.guard??S.threads.get(thread)?.guard??'';
  S.pending.set(id,{thread,op:v.op,key:draftKey(),...meta});keepPending();
  if(!write({id,thread,guard,...v})){S.pending.delete(id);keepPending();return false}
  setTimeout(()=>{if(S.pending.has(id)&&connected())write({op:'status',id})},10000);
  composer();
  return true
}
function receipt(v){
  const job=S.pending.get(v.id);
  if(!job){if(v.status==='denied')notify('当前设备无权执行此操作');return}
  S.pending.delete(v.id);keepPending();
  const ok=v.status==='accepted'||v.status==='queued';
  if(!ok){
    if(Object.values(sharedOps).includes(job.op)){
      notify('主机未确认这项设置，请检查连接和设备权限');refreshPreferences();return
    }
    if(job.op==='model'||job.op==='config')pickerFailed(job.thread);
    const reason={stale:'会话或模型已更新，请重新确认',resolved:'审批已由另一台设备处理',conflict:'请求内容已变化，未重复执行',denied:'当前设备没有该权限，或输入已失效',failed:'主机没有完成这次操作',missing:'未找到回执',unknown:'主机无法确认结果'};
    if(v.status==='missing'||v.status==='unknown'){
      const d=draft(job.key||job.thread||S.current);
      d.unknown=true;
      sheet('请先核对上次操作',p('主机无法确认结果。请先检查最新消息和文件，系统没有重发。'),
        button('我已核对',()=>{d.unknown=false;closeSheet();composer()},'primary'))
    }else notify(reason[v.status]||'操作未完成');
    if(job.op==='answer')renderAsk(true);
    if(job.op==='translate'){
      S.threads.get(job.thread)?.translations?.delete(job.translation);showHistory()
    }
    if(job.op==='new')composer();
  }else{
    const newHere=job.op==='new'&&S.create===S.drafts.get(job.key);
    if(job.op==='new'&&job.key){
      const d=S.drafts.get(job.key);
      d?.files.forEach(releaseFile);S.drafts.delete(job.key);
      if(newHere){S.create=null;closeSheet()}
    }
    job.done?.(v);
    if(job.sent){
      const d=draft(job.key);
      job.sent.files.forEach(releaseFile);
      if(d.text===job.sent.text)d.text='';
      d.files=d.files.filter(f=>!job.sent.files.includes(f));
      d.refs=d.refs.filter(r=>!job.sent.refs.includes(r));
      if(!d.text)d.guard='';
      if(job.key===draftKey()){textBox.value=d.text;sizeDraft();renderDraftPreview()}
    }
    if(v.status==='queued')notify('已排队');
    if(job.op==='model'||job.op==='config')pickerAck(job);
    if(job.op==='answer')notify('审批已提交');
    if(job.op==='side'&&prefs.detailMode==='stay'){
      if(S.sideDraft&&job.thread===S.current)closeSideDraft();
      notify('已在侧聊中发送')
    }else if(['fork','side','new'].includes(job.op)&&(newHere||job.thread===S.current)){
      if(S.threads.get(v.thread)?.title)openChat(v.thread);else S.openAfter=v.thread
    }
    if(job.op==='config'||job.op==='model')requestOptions(S.threads.get(job.thread))
  }
  composer()
}
function sizeDraft(){textBox.style.height='auto';textBox.style.height=textBox.scrollHeight+'px'}
function composer(){
  const t=S.create||current();if(!t||S.route!=='chat')return;
  const d=draft(),busy=running(t)&&!S.sideDraft;
  const pending=[...S.pending.values()].some(x=>S.create?x.op==='new':x.thread===S.current&&!['seen','translate'].includes(x.op));
  const ready=connected()&&canWrite()&&(S.create?!!t.agent:!!t.guard)&&!pending&&!t.reverting&&!t.archived&&!t.controlled;
  const command=/^\/(side|btw)(?:\s|$)/i.test(d.text);
  const side=S.sideDraft||command,hasInput=!!(d.text.trim()||d.files.length||d.refs.length);
  const compose=$('#compose'),meta=$('#composer-meta');
  compose.hidden=!canWrite()||!!t.archived||!!t.controlled;
  compose.classList.toggle('expanded',!!S.create||!!d.text||hasInput||document.activeElement===textBox||!!d.edit);
  meta.textContent=!canWrite()?'只读设备 · 可查看会话、改动和文件':t.archived?'已归档 · 恢复后可以继续对话':t.controlled?'此会话由其他会话控制':!connected()?'重连中，草稿已保留':t.reverting?'主机正在回退对话，完成后可以继续发送':'';
  meta.hidden=!meta.textContent;
  renderQuotes(d);renderQueue(t);renderConfig(t,!!ready);
  $('#new-project').hidden=!S.create;
  if(S.create){
    $('#new-project').disabled=!!d.files.length||pending||S.fixedProject;
    $('#new-project').replaceChildren(projectBadge(project()),span(project()?.title),icon('down'))
  }
  $('#attach').disabled=!connected()||!!d.edit;
  $('#stop').hidden=!busy||hasInput;$('#stop').disabled=!ready;
  const canSpeak=!$('#speak').hidden&&!busy&&!hasInput;
  $('#speak').hidden=!canSpeak;
  $('#send').hidden=canSpeak||busy&&!hasInput;
  $('#send').disabled=!ready||!S.agents.some(a=>a.id===(t.next||t.agent)&&a.available)||!!d.unknown||d.files.some(f=>!f.complete)||!hasInput||!!t.ask&&!side||!!t.picking;
  const steer=prefs.followup==='steer'&&t.canSteer;
  $('#send').setAttribute('aria-label',d.edit?'保存排队消息':side?'发送侧聊':busy?(steer?'插话':'排队'):'发送');
  $('#send').replaceChildren(icon(d.edit?'check':'send'));
  textBox.readOnly=!!S.create&&pending;
  textBox.placeholder=d.edit?'编辑排队消息':S.create?'想让 Agent 做什么…':S.sideDraft?'在新侧聊里提问':busy?(steer?'发送插话，长按排队':t.canSteer?'发送排队，长按插话':'下一条消息将排队'):'给 '+agentName(t.next||t.agent)+' 发消息…';
  showFiles(d)
}
function sendMessage(intent=''){
  if($('#send').disabled)return;
  if(S.create){sendNew();return}
  const d=draft(),t=current();
  if(d.edit){saveQueuedEdit(t,d);return}
  if(!t||!connected()||!canWrite()||!t.guard||d.unknown||t.archived||t.controlled||d.files.some(f=>!f.complete))return;
  const side=S.sideDraft||/^\/(side|btw)(?:\s|$)/i.test(d.text);
  const clean=side?d.text.replace(/^\/(side|btw)(?:\s|$)/i,'').trim():d.text;
  if(side&&(!t.turn||t.side)){notify('请在已有消息的主会话中使用侧聊');return}
  if(side&&!clean&&!S.sideDraft){sideDraft(true,true);return}
  if(!clean.trim()&&!d.files.length&&!d.refs.length)return;
  const quotes=d.refs.map(r=>'> '+r.text.replaceAll('\n','\n> ')).join('\n\n');
  const text=[quotes,clean||(d.files.length?'请查看附件。':'')].filter(Boolean).join('\n\n');
  if(new TextEncoder().encode(text).length>64000){notify('消息和引用过长，请缩短后发送');return}
  if(d.guard&&d.guard!==t.guard&&!side){
    d.guard=t.guard;
    sheet('会话已更新',p('这份草稿写好后，会话状态有变化。请核对第 '+t.turn+' 轮的结果和当前模型。'),
      hint([agentName(t.next||t.agent),t.nextModel||t.activeModel].filter(Boolean).join(' · ')),
      button('保留草稿，返回核对',closeSheet,'primary'));return
  }
  mentionVersion++;$('#commands').hidden=true;
  dispatch({op:side?'side':'send',text,intent:side?'':intent,files:d.files.map(f=>f.id),guard:t.guard},
    {sent:{text:d.text,files:d.files.slice(),refs:d.refs.slice()}})
}

function decisionNotice(t,v){
  if($('#sheet').dataset.ask===String(v.seq))closeSheet();
  t.handled='已由'+(v.device==='桌面'?' Mac ':v.device)+'处理 · '+v.result;
  clearTimeout(t.decisionTimer);
  t.decisionTimer=setTimeout(()=>{t.handled='';if(t===current())renderAsk(true)},2000);
  renderAsk(true)
}
function changeAsk(by){
  const t=current();if(!t?.asks?.length)return;
  t.askIndex=((t.askIndex||0)+by+t.asks.length)%t.asks.length;renderAsk(true)
}
function renderAsk(force=false){
  const t=current(),box=$('#ask');
  if(S.sideDraft){box.hidden=true;return}
  if(t&&t.askIndex>=t.asks?.length)t.askIndex=0;
  const ask=t?.asks?.[t.askIndex||0]||t?.ask;
  const stamp=ask?[t.thread,ask.seq,t.guard,S.session?.revision,connected()].join('.'):t?.handled&&!t.waiting?t.handled:'';
  if(!force&&box.dataset.key===stamp){box.hidden=!stamp;return}
  box.dataset.key=stamp;box.hidden=!stamp;box.replaceChildren();
  if(!ask){
    if(t?.handled)box.append(el('p','good',t.handled));
    return
  }
  const guard=t.guard,thread=t.thread;
  const next=t.waiting>1?button(((t.askIndex||0)+1)+' / '+t.waiting,()=>changeAsk(1),'bare ask-next','next'):null;
  const head=stack(row(icon('shield'),el('strong','grow ask-name ell',agentName(t.agent)+' · '+(ask.title||'等待确认')),next),
    hostPath(t.worktree||project()?.path||'','ask-place'));
  box.append(head);
  if(ask.truncated){head.append(hint("请求过长，请在工作主机查看完整内容并处理。"));return}
  const reply=(choice,answers)=>{
    if(!connected()||current()?.guard!==guard||!current()?.asks?.some(x=>x.seq===ask.seq)){notify('请求已更新，请重新核对');return}
    if(dispatch({op:'answer',thread,guard,seq:ask.seq,choice,answers})){
      if($('#sheet').dataset.ask===String(ask.seq))closeSheet();
      for(const btn of box.querySelectorAll('button'))btn.disabled=true;
      for(const secret of box.querySelectorAll('input[type=password]'))secret.value=''
    }
  };
  let form;
  try{
    const data=JSON.parse(ask.detail);
    form=data['rcode.questions']??data['ycode.questions']
  }catch{}
  if(Array.isArray(form)){
    const rows=form.map((q,i)=>{
      const group=stack(el('strong','',q.question));
      const choices=(q.options||[]).map(o=>{
        const inp=Object.assign(el('input'),{type:q.multi?'checkbox':'radio',name:'choice-'+i,value:o.label,disabled:!canWrite()});
        group.append(el('label','choice',inp,grow(o.label,o.description?p(o.description):null)));
        return inp
      });
      let own;
      if(q.other||!choices.length){
        own=input(choices.length?'其他答案':'请输入回答');
        own.type=q.secret?'password':'text';own.disabled=!canWrite();own.maxLength=2048;
        if(q.secret)own.autocomplete='new-password';
        group.append(own);
        if(!q.multi){
          own.oninput=()=>choices.forEach(c=>c.checked=false);
          for(const c of choices)c.onchange=()=>own.value=''
        }
      }
      head.append(group);
      return ()=>[q.id,choices.filter(x=>x.checked).map(x=>x.value).concat(own?.value?[own.value]:[])]
    });
    if(canWrite())head.append(row(button('取消',()=>reply('')),button('提交回答',()=>{
      const answers=Object.fromEntries(rows.map(fn=>fn()));
      if(Object.values(answers).some(a=>!a.length)){notify('请回答每一项问题');return}
      reply('',answers)
    },'primary')));
  }else{
    const choices=ask.choices||[];
    const allow=choices.find(x=>x.kind==='allow_once'||/^(允许一次|allow once)$/i.test(x.name));
    const reject=choices.find(x=>x.kind==='reject_once'||/^(拒绝|reject|deny)$/i.test(x.name));
    const primary=[reject,allow].filter(Boolean);
    const act=o=>button(o.name||o.optionId,()=>reply(o.optionId),o===allow?'blue':'');
    const details=()=>{
      sheet('请求详情',p(S.host.label+' · '+(t.worktree||project()?.path||'')),el('pre','',ask.detail||ask.title),
        ...canWrite()?choices.map(act):[]);
      $('#sheet').dataset.ask=String(ask.seq)
    };
    if(ask.detail){
      const detail=el('pre','ask-detail',ask.detail);
      detail.tabIndex=0;detail.title='查看请求详情';detail.onclick=details;
      detail.onkeydown=e=>{if(e.key==='Enter')details()};
      head.append(detail)
    }
    if(canWrite()){
      const actions=el('div','row');
      if(!choices.length)actions.append(button('取消请求',()=>reply('')));
      else if(choices.length<=2)actions.append(...(primary.length===choices.length?primary:choices).map(act));
      else{
        actions.append(...primary.map(act));
        actions.append(primary.length?actionIcon('更多选项','more',details):button('查看选项',details))
      }
      head.append(actions)
    }
  }
  if(!canWrite())head.append(p('此设备为只读，请在工作主机上处理。'));
  if(!connected())box.querySelectorAll('button').forEach(b=>b.disabled=true)
}

function chooseInitialModel(d){
  if(d.agent&&S.agents.some(a=>a.id===d.agent&&a.available))return;
  const available=S.agents.filter(a=>a.available);
  const recent=[...S.threads.values()].filter(t=>t.project===d.project&&!t.archived&&!t.side&&t.turn)
    .sort((a,b)=>b.updated-a.updated).find(t=>available.some(a=>a.id===(t.next||t.agent)));
  const defaults=projectDefaults(d.project);
  const chosen=recent&&!defaults.host&&(!defaults.agent||defaults.savedAt&&recent.updated*1000>defaults.savedAt)
    ?{agent:recent.next||recent.agent,model:recent.nextModel||recent.activeModel}:defaults;
  d.agent=available.find(a=>a.id===chosen.agent)?.id||available[0]?.id||'';
  d.model=d.agent===chosen.agent?chosen.model||'':'';
  d.choices={};d.catalog=null;
  previewModels(d.agent,d.model)
}
function switchProject(id){
  if(!S.create||S.create.project===id||S.fixedProject)return;
  if(S.create.files.length){notify('请先移除当前项目的附件');return}
  const prior=S.create;
  const next=draft('new:'+id);
  // 已有草稿各自保留。空项目接收正在写的首问。
  if(!next.text&&!next.files.length){next.text=prior.text;prior.text=''}
  createThread(id)
}
function createThread(projectID,restoring=false){
  if(!canWrite()||!connected())return;
  if(!S.projects.size){notify('请先在工作主机添加一个项目');return}
  const fixed=restoring?S.fixedProject:S.route==='work';
  const id=projectID||S.workProject||current()?.project||$('#filter').value||projectsByActivity()[0].project;
  if(!S.projects.has(id))return;
  leavePage();
  S.fixedProject=fixed;
  const d=S.create=draft('new:'+id);
  d.project=id;d.choices||={};d.picking=null;
  if(d.agent)previewModels(d.agent,d.model);
  chooseInitialModel(d);
  panel('chat');
  $('#topic').hidden=$('#ask').hidden=$('#latest').hidden=true;
  $('#dialogue').hidden=false;
  $('#name').textContent='新会话';$('#subtitle').textContent=S.host.label+' · '+project().title;
  $('#host').setAttribute('aria-label','选择项目 · '+project().title);
  $('#back').setAttribute('aria-label','返回会话列表');$('#back').replaceChildren(icon('back'));
  $('#new-project').onclick=()=>projectPicker(id,switchProject);
  document.title='新会话 · RCode';
  view.replaceChildren(el('div','intro new-intro',projectBadge(project()),title('在 '+project().title+' 里开始'),
    d.agent?null:p('主机上暂无可用模型')));
  textBox.value=d.text;composer();renderDraftPreview();sizeDraft();
  if(!restoring)textBox.focus({preventScroll:true})
}
function sendNew(){
  const d=S.create;
  if(!d||!d.agent||!connected()||d.picking||d.files.some(f=>!f.complete))return;
  if(/^\/(side|btw)(?:\s|$)/i.test(d.text)){notify('先发送第一条消息，再开侧聊');return}
  const text=d.text.trim()?d.text:d.files.length?'请查看附件。':'';
  if(!text)return;
  dispatch({op:'new',project:d.project,thread:'0',agent:d.agent,model:d.model,mode:d.choices.mode,
    effort:d.choices.thought_level,speed:d.choices._speed,text,files:d.files.map(f=>f.id)})
}
function bindChat(){
  bindQuoteSelection();
  $('.composer-options').addEventListener('pointerdown',e=>{if(e.target.closest('button'))e.preventDefault()});
  $('#model').onclick=changeModel;
  const useSteer=()=>prefs.followup==='steer'&&current()?.canSteer;
  $('#send').onclick=()=>sendMessage(running(current())?(useSteer()?'steer':'queue'):'send');
  hold($('#send'),()=>running(current())&&current().canSteer&&!S.sideDraft?sendMessage(useSteer()?'queue':'steer'):$('#send').onclick());
  textBox.onfocus=()=>{composer();sizeDraft()};
  textBox.onblur=()=>setTimeout(()=>{if(!activeOptions&&!$('#sheet').open)composer()},160);
  $('#stop').onclick=()=>{
    const t=current(),guard=t.guard,id=t.thread;
    sheet('停止当前轮？',p(S.host.label+' · '+t.title),hint('只停止打开此提示时正在执行的这一轮。'),
      button('确认停止',()=>{if(dispatch({op:'stop',thread:id,guard}))closeSheet()},'danger'))
  };
  textBox.oninput=()=>{
    const d=draft();if(!d.text||!textBox.value)d.guard=current()?.guard||'';
    d.text=textBox.value;sizeDraft();composer();renderCommands();renderDraftPreview()
  };
  textBox.onkeydown=e=>{
    if(e.key==='Enter'&&!e.isComposing&&e.keyCode!==229&&!e.shiftKey&&(e.metaKey||e.ctrlKey||prefs.enter==='send')){
      e.preventDefault();
      if((e.metaKey||e.ctrlKey)&&running(current())&&current()?.canSteer)sendMessage(useSteer()?'queue':'steer');
      else $('#send').click()
    }
  };
  $('#latest').onclick=()=>view.scrollTop=view.scrollHeight;
  view.onscroll=()=>{if(atBottom())$('#latest').classList.remove('fresh');$('#latest').hidden=!!S.create||atBottom()};
}
