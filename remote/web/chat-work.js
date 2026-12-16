'use strict';
// 与 Mac 的工作树一样，轮次、工具组和步骤分别折叠。只记用户手动改过的状态。
const workKinds={
  read:['file','读取了','个文件'],edit:['edit','编辑了','个文件'],search:['search','搜索了','次'],
  execute:['terminal','运行了','条命令'],fetch:['link','获取了','个网页'],list:['folder','列出了','个目录'],
  other:['layers','调用了','个工具'],agent:['agent','委派了','个任务']
};
const titleKinds={$:'execute',bash:'execute',run:'execute',read:'read',edit:'edit',write:'edit',multiedit:'edit',
  grep:'search',search:'search',glob:'list',ls:'list',list:'list',webfetch:'fetch',websearch:'fetch',agent:'agent',task:'agent'};
function toolType(x){
  if(x.toolKind==='delete'||x.toolKind==='move')return 'edit';
  if(Object.hasOwn(workKinds,x.toolKind))return x.toolKind;
  // 兼容只提供标题的主机。
  const name=(x.title||'').split(/[:\s]/,1)[0].toLowerCase();
  return Object.hasOwn(titleKinds,name)?titleKinds[name]:'other'
}
function workToggle(key,initial,cls,update){
  const choices=current().workOpen??=new Map();
  const b=button('',()=>set(b.getAttribute('aria-expanded')!=='true'),'bare '+cls);
  function set(open){
    choices.set(key,open);
    b.setAttribute('aria-expanded',String(open));
    update(open);
    $('#latest').hidden=atBottom()
  }
  b.setAttribute('aria-expanded',String(choices.get(key)??initial));
  b.reveal=()=>{if(b.getAttribute('aria-expanded')!=='true')set(true)};
  return b
}
function revealMessage(node){
  node.querySelector('.work-step')?.reveal();
  for(let p=node;p&&p!==view;p=p.parentElement){
    p.workToggle?.reveal();
    if(p.tagName==='DETAILS')p.open=true
  }
}
function workHeading(key,open,cls,mark,label,live,failed,update){
  const b=workToggle(key,open,'work-heading '+cls,update);
  b.classList.toggle('live',live);b.classList.toggle('failed',failed);
  b.append(el('span','work-mark',mark,icon('down')),label,icon('next'));
  return b
}
const workTime=secs=>'用时 '+(secs>=60?Math.floor(secs/60)+' 分 ':'')+secs%60+' 秒';
function turnHeading(user,seq,live,failed,open,update){
  const t=current(),who=user?.title;
  const agent=who?.startsWith('agent:')?who.slice(6):t.agent;
  const model=user?.workModel||(live?t.activeModel||t.catalog?.model:'');
  const name=user?.workLabel||flatOptions(S.models.get(agent)).find(o=>o.value===model)?.name;
  const label=el('span','work-label',span(name&&!name.startsWith('\x01')?name:model||agentName(agent)));
  const secs=user?.status||0;
  if(live&&t.started){
    const clock=el('time','',duration(t));clock.dataset.clock=t.thread;
    label.append('运行中',clock)
  }else if(live)label.append('运行中');
  else if(secs>0)label.append(el('time','',workTime(secs)));
  else label.append('工作过程');
  const b=workHeading('turn:'+seq,open,'work-title',providerMark(agent,model),label,live,failed,update);
  b.dataset.work=seq;
  return b
}

// 仅从网页已有的命令标题提取短标签。含引号或括号的参数不参与分段。
function commandTags(line){
  if(!/[;\n]|&&|\|\|/.test(line)||line.includes('<<'))return [];
  const tags=new Set();
  line=line.replace(/^(?:\S*\/)?(?:ba|z)?sh -l?c (['"])([^'"]+)\1$/s,'$2');
  let start=0,quote='',depth=0,parts=0;
  for(let i=0;i<=line.length;i++){
    const c=line[i];
    if(c==='\\'&&quote!=="'"){i++;continue}
    if(quote){if(c===quote)quote='';continue}
    if(c==='"'||c==="'"||c==='`'){quote=c;continue}
    if(c==='('||c==='{')depth++;
    if(c===')'||c==='}')depth--;
    const pair=c==='&'&&line[i+1]==='&'||c==='|'&&line[i+1]==='|';
    if(depth||i<line.length&&c!==';'&&c!=='\n'&&!pair)continue;
    const [cmd,arg]=line.slice(start,i).trim().split(/\s+/,2);
    start=i+1;if(pair){start++;i++}
    if(cmd)parts++;
    let tag=cmd.split('/').pop();
    if(!/^[\w.][\w.-]*$/.test(tag)||/^(cd|pwd|echo|printf|true|false|sleep|clear)$/.test(tag))continue;
    if(/^(git|npm|pnpm|cargo|go|docker|yarn)$/.test(tag)&&/^[\w][\w-]{0,15}$/.test(arg||''))tag+=' '+arg;
    tags.add(tag)
  }
  return parts>1&&!depth&&!quote?[...tags]:[]
}
function toolStep(n,x){
  const kind=toolType(x),title=x.title||'工具调用';
  const line=kind==='execute'?title.replace(/^(?:\$|Bash:|run:)\s+/,''):'';
  const tags=commandTags(line);
  const detail=el('pre','work-detail');
  function show(open){
    if(open)detail.textContent=line||title;
    detail.hidden=!open
  }
  const b=workToggle('step:'+x.seq,false,'work-step',show);
  show(b.getAttribute('aria-expanded')==='true');
  if(tags.length){
    const chips=el('span','work-tags',...tags.slice(0,3).map(tag=>el('code','ell',tag)));
    if(tags.length>3)chips.append(el('code','','+'+(tags.length-3)));
    b.append(chips)
  }else{
    const short=title.replace(/^(read|edit|write|grep|search|glob|ls|list|webfetch|websearch): /i,()=>workKinds[kind][1].slice(0,-1)+' ');
    b.append(el('span',line?'ell mono':'ell',line||short))
  }
  if(x.status!==2)b.append(el('small','',x.status===3?'失败':x.status===4?'已跳过':x.status===0?'等待中':'运行中'));
  b.append(icon('next'));n.append(b,detail);
  n.classList.toggle('failed',x.status===3);
  n.classList.toggle('unfinished',x.status<2);
  if(kind==='agent')b.prepend(icon('agent'))
}
function foldBranch(tree,open){
  tree.hidden=!open&&!tree.querySelector('.unfinished');
  tree.classList.toggle('folded',!open)
}
function toolGroup(rows,live,finished){
  const tools=rows.filter(x=>x.kind==='tool'),counts=new Map();
  for(const tool of tools){
    const kind=toolType(tool);
    counts.set(kind,(counts.get(kind)||0)+1)
  }
  const active=tools.findLast(x=>x.status<2),failed=tools.some(x=>x.status===3);
  const most=[...counts.keys()].sort((a,b)=>counts.get(b)-counts.get(a))[0];
  const text=active?.title||[...counts].map(([kind,n])=>{
    const [,verb,unit]=workKinds[kind];return verb+' '+n+' '+unit
  }).join(' · ');
  const steps=el('div','work-tree steps',...rows.map(x=>el('div','work-row',message(x))));
  const group=el('div','work-row group');
  const toggle=workHeading('group:'+tools[0].seq,!!active||live||failed&&!finished,'work-group',icon(workKinds[most][0]),
    span(text),!!active||live,failed,open=>foldBranch(steps,open));
  steps.workToggle=toggle;foldBranch(steps,toggle.getAttribute('aria-expanded')==='true');
  group.append(toggle,steps);
  return group
}
function appendTurn(frag,rows,last){
  const user=rows[0].kind==='user'&&!rows[0].steer?rows.shift():null;
  if(user)frag.append(message(user));
  if(!rows.length)return;
  const live=last&&running(current());
  const ordinary=x=>x.kind==='tool'&&toolType(x)!=='agent';
  const lastTool=rows.findLastIndex(ordinary);
  const visual=rows.findIndex(x=>x.kind==='visual');
  const answer=rows.findLastIndex(x=>x.kind==='assistant'&&x.text);
  const hasAnswer=answer>lastTool&&answer>visual;
  // 历史回复不带操作按钮，仍按分叉线前的每轮末条回复折叠工作过程。
  const finished=!live&&(visual>=0||hasAnswer&&(rows[answer].complete||rows[answer].past));
  const end=lastTool>=0?(hasAnswer?answer:rows.length):Math.max(0,visual);
  const failed=rows.some(x=>x.kind==='error'||ordinary(x)&&x.status===3);
  const part=x=>ordinary(x)||x.kind==='assistant'&&!x.complete;
  const sections=[];
  let heading;
  if(end&&rows.slice(0,end).some(part)){
    const seq=user?.seq||S.turns[rows[0].turn-1]||rows[0].seq;
    heading=turnHeading(user,seq,live,failed&&!finished,!finished,open=>{
      for(const section of sections)foldBranch(section,open)
    });
    frag.append(heading)
  }
  for(let i=0;i<rows.length;){
    if(!heading||i>=end||!part(rows[i])){
      if(i===visual&&!heading&&!live&&user?.status)frag.append(el('div','visual-work',workTime(user.status)));
      frag.append(message(rows[i++]));continue
    }
    // 页面和独立卡片必须仍是时间线的直接子节点，避免重建 iframe。
    const tree=el('div','work-tree');
    tree.workToggle=heading;
    sections.push(tree);frag.append(tree);
    while(i<end&&part(rows[i])){
      if(!ordinary(rows[i])){tree.append(el('div','work-row',message(rows[i++])));continue}
      let tail=i;
      for(let j=i+1;j<end&&part(rows[j]);j++)if(ordinary(rows[j]))tail=j;
      const group=rows.slice(i,tail+1);
      tree.append(toolGroup(group,live&&tail===lastTool&&!hasAnswer,finished));
      i=tail+1
    }
    foldBranch(tree,heading.getAttribute('aria-expanded')==='true')
  }
}
function appendHistory(frag,items){
  let rows=[];
  function flush(last){
    const extra=rows.find(x=>x.extra&&!x.past);
    const shown=rows.filter(x=>x.kind==='tool'
      ?toolType(x)==='agent'||prefs.tools==='all'||x.status<2||prefs.tools==='failed'&&x.status!==2
      :x.kind!=='assistant'||x.text);
    if(shown.length)appendTurn(frag,shown,last);
    if(extra)frag.append(el('div','message',replyActions(extra)));
    rows=[]
  }
  for(const x of items){
    if(x.kind==='origin'||x.kind==='user'&&!x.steer)flush(false);
    rows.push(x)
  }
  flush(true)
}
