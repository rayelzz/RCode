'use strict';
// 会话与新会话共用控件。草稿只记明确选过的项，已创建的会话等主机确认后再显示。
const pickerPanel=$('#option-panel');
const flatOptions=opt=>(opt?.options||[]).flatMap(o=>o.options||[o]).filter(o=>o.value);
const cleanOption=o=>o?.name&&!o.name.startsWith('\x01')?o.name:o?.value||'默认';
const effortLabels={none:'不思考',off:'不思考',minimal:'最少',low:'低',medium:'中',high:'高',xhigh:'超高',max:'最高',ultra:'极致'};
const effortName=o=>Object.hasOwn(effortLabels,o.value)?effortLabels[o.value]:o.value;
function compactModel(name){
  if(/^GPT-\d/i.test(name))return name.slice(4).replaceAll('-',' ');
  return name.replace(/^Claude (?=.)/i,'')
}
function pickerIcon(id){
  const svg=document.createElementNS('http://www.w3.org/2000/svg','svg');
  svg.setAttribute('viewBox','0 0 24 24');svg.setAttribute('aria-hidden','true');
  const use=document.createElementNS(svg.namespaceURI,'use');
  use.setAttribute('href','#'+id);
  svg.dataset.name=id;svg.append(use);
  return svg
}
function providerMark(agent,model=''){
  const keys=[[/claude|anthropic|opus|sonnet|haiku/,'claude'],[/codex|openai|gpt|^o[1-9]/,'openai'],[/antigravity|^agy$/,'antigravity'],
    [/gemini/,'gemini'],[/qwen/,'qwen'],[/cursor/,'cursor'],[/copilot/,'githubcopilot'],[/grok/,'grok'],[/opencode/,'opencode'],[/deepseek/,'deepseek']];
  for(const name of [model,S.agents.find(a=>a.id===agent)?.brand,agent]){
    const key=name&&keys.find(([re])=>re.test(name.toLowerCase()))?.[1];
    if(key)return pickerIcon(key)
  }
  return icon('terminal')
}
const permissionModes={
  plan:['lock','计划','先查看和规划，确认后再修改文件。'],
  acceptEdits:['pen-line','接受编辑','自动接受文件编辑，其他操作按需确认。'],
  default:['shield-check','询问','需要授权的操作会先请你确认。'],
  ask:['lock','询问','需要授权的操作会先请你确认。'],
  'read-only':['lock','只读','只读取文件，修改或联网前先询问。'],
  'workspace-write':['shield-check','按需确认','在工作区内执行，需要额外权限时询问。'],
  bypassPermissions:['shield-off','完全访问','允许执行命令和编辑，无需确认。']
};
// Codex 自带的三档预设；后三个是旧会话里存着的值，按最接近的预设显示。
permissionModes['danger-full-access']=permissionModes.never=permissionModes.bypassPermissions;
permissionModes['on-request']=permissionModes['workspace-write'];
permissionModes.untrusted=permissionModes['read-only'];
const permissionInfo=o=>Object.hasOwn(permissionModes,o.value)?permissionModes[o.value]:['shield-check',cleanOption(o),'使用当前模型提供的权限规则。'];
function optionsOf(t){
  const create=t===S.create||!!t.onPick,agent=create?t.agent:t.next||t.agent;
  if(agent&&!S.agents.some(a=>a.id===agent&&a.available))
    return {create,agent,model:'',full:'选择模型',short:'选择模型',fields:{},chosen:()=>null,effort:''};
  const catalog=t.catalog||S.models.get(agent);
  const model=(create?t.model:t.nextModel||t.activeModel)||catalog?.model||'';
  const name=flatOptions(catalog).find(o=>o.value===model)?.name;
  const full=name&&!name.startsWith('\x01')?name:model&&model!=='default'?model:agentName(agent);
  const fields=Object.fromEntries((catalog?.controls||[]).map(c=>[c.id,c]));
  // 目录里的权限可能是上次的偏好，首问只发送这份草稿明确选择的权限。
  const value=k=>create&&t.choices?.[k]||(create&&k==='mode'?null:fields[k]?.value);
  const chosen=k=>flatOptions(fields[k]).find(o=>o.value===value(k));
  const effort=chosen('thought_level');
  return {create,agent,catalog,model,full,short:compactModel(full),fields,chosen,effort:effort?effortName(effort):''}
}

function renderOptionBar(t,b,box,ready){
  const {create,agent,model,full,short,effort,fields,chosen}=optionsOf(t);
  const speeds=flatOptions(fields._speed),speed=chosen('_speed');
  b.disabled=!ready;
  b.classList.toggle('pending',!!t.picking);
  b.replaceChildren(providerMark(agent,model),span(short),effort?el('span','effort-value ell',effort):'',icon('down'));
  b.title=[agentName(agent),full,effort].filter(Boolean).join(' · ');
  b.setAttribute('aria-label','选择模型 · '+b.title);
  b.setAttribute('aria-haspopup','dialog');
  b.setAttribute('aria-expanded',String(activeOptions?.owner===t&&activeOptions.kind==='model'));
  const buttons=[];
  if(speeds.length>1&&speed&&speed.value!==speeds[0].value){
    const fast=actionIcon('快速模式已开启','bolt',()=>openOptions(t,'model',b),'speed');
    fast.disabled=!ready;
    buttons.push(fast)
  }
  if(!S.sideDraft&&flatOptions(fields.mode).length>1){
    const selected=chosen('mode');
    const [mark,name]=create&&!selected?['shield-check','权限']:permissionInfo(selected||{value:fields.mode.value});
    const mode=button('',()=>openOptions(t,'mode',mode),'bare permission-chip');
    mode.title=create&&!selected?'选择权限模式':'权限模式 · '+name;
    mode.setAttribute('aria-label',mode.title);
    mode.setAttribute('aria-haspopup','dialog');
    mode.setAttribute('aria-expanded',String(activeOptions?.owner===t&&activeOptions.kind==='mode'));
    mode.append(pickerIcon(mark),span(name),icon('down'));
    mode.disabled=!ready;
    buttons.push(mode)
  }
  box.replaceChildren(...buttons)
}

let activeOptions;
function previewModels(agent,model=''){
  if(agent&&connected())write({op:'models',thread:'0',agent,model})
}
function receiveModels(v){
  const t=S.threads.get(v.thread),agent=v.agent||t?.agent,d=S.create;
  if(!agent||!S.agents.some(a=>a.id===agent&&a.available))return;
  if(!v.requested)S.models.set(agent,v);
  if(t&&agent===(t.next||t.agent)){
    t.activeModel=v.model||'';
    t.catalog=v;
    settleChoice(t)
  }
  if(!t&&d?.agent===agent&&(v.requested||'')===(d.model||'')){
    d.catalog=v;
    for(const [key,value] of Object.entries(d.choices)){
      if(!flatOptions(v.controls?.find(c=>c.id===key)).some(o=>o.value===value))delete d.choices[key]
    }
    settleChoice(d);
    composer()
  }
  if(activeOptions)refreshPicker()
}
function closeOptions(refocus=false){
  const a=activeOptions;
  activeOptions=null;
  if(pickerPanel.open)pickerPanel.close();
  if(pickerPanel.contains(toastNode))$('#app').append(toastNode);
  pickerPanel.replaceChildren();
  if(!a)return;
  a.anchor.setAttribute('aria-expanded','false');
  if(a.owner===S.create||a.owner===current()){
    if(refocus||a.owner===S.create)textBox.focus({preventScroll:true});
    composer()
  }
}
pickerPanel.addEventListener('cancel',e=>{e.preventDefault();closeOptions()});
pickerPanel.addEventListener('click',e=>{
  if(e.target!==pickerPanel)return;
  const r=pickerPanel.getBoundingClientRect();
  if(e.clientX<r.left||e.clientX>r.right||e.clientY<r.top||e.clientY>r.bottom)closeOptions()
});

function clearPick(t,reason=''){
  if(!t?.picking)return;
  clearTimeout(t.picking.timeout);t.picking=null;
  if(t===current()||t===S.create){
    if(reason)notify(reason);
    refreshPicker();composer()
  }
}
function pickerFailed(thread){clearPick(S.threads.get(thread))}
function pickerAck(job){
  const t=S.threads.get(job.thread);
  if(!t?.picking)return;
  t.picking.ack=true;
  settleChoice(t)
}
function updatePickerState(t){
  if(t.picking)settleChoice(t);
  if(activeOptions?.owner===t)refreshPicker()
}
function setControl(t,id,value){
  if(t===S.create){
    t.choices[id]=value;
    refreshPicker();composer();return
  }
  if(t!==current()||t.archived||t.controlled||S.sideDraft)return;
  trackPick(t,{id,value},{op:'config',thread:t.thread,intent:id,choice:value})
}
function trackPick(t,pick,op){
  t.picking=pick;
  if(op&&!dispatch(op)){clearPick(t);return}
  pick.timeout=setTimeout(()=>{
    if(t.picking!==pick)return;
    if(t!==S.create)requestOptions(t);
    clearPick(t,'主机还没有确认，请核对当前模型和配置')
  },1400);
  refreshPicker();composer()
}
function settleChoice(t){
  const pending=t.picking;
  if(!pending||t!==S.create&&!pending.ack)return;
  const state=optionsOf(t);
  if(pending.id!=='model'){
    if(state.chosen(pending.id)?.value!==pending.value)return
  }else{
    if(state.agent!==pending.agent)return;
    if(pending.value&&(!t.catalog||t!==S.create&&t.catalog.model!==pending.value))return;
    if(t===S.create&&pending.value&&t.catalog?.requested!==pending.value)return
  }
  if(t!==S.create&&draftExists(t.thread))draft(t.thread).guard=t.guard;
  clearPick(t);
  if(pending.id!=='model'||!pending.previous)return;
  // 只有本机主动切换模型才保留相同档位。其他设备的新设置只刷新展示，不反向写回。
  const levels=flatOptions(state.fields.thought_level);
  if(!levels.length)return;
  const kept=levels.find(o=>o.value===pending.previous.value);
  const fallback=levels.find(o=>o.isDefault)||state.chosen('thought_level');
  const choice=kept||fallback;
  if(choice&&choice.value!==state.chosen('thought_level')?.value&&(t===S.create||t===current()))setControl(t,'thought_level',choice.value)
}
function chooseOption(id,value,agent){
  const a=activeOptions;
  if(!a||!canWrite()||!connected())return;
  if(id==='model'&&!S.agents.some(p=>p.id===agent&&p.available))return;
  const t=a.owner;
  if(t.onPick){
    const choice=flatOptions(S.models.get(agent)).find(o=>o.value===value);
    t.onPick(agent,value,choice&&cleanOption(choice));
    closeOptions();return
  }
  if(t.picking||(t!==S.create&&t!==current()))return;
  const old=optionsOf(t);
  if(id!=='model'){
    if(value!==old.chosen(id)?.value)setControl(t,id,value);
    else refreshPicker();
    if(id==='mode')closeOptions(true);
    return
  }
  a.filter=agent;a.query=a.find.value='';a.cursor=-1;
  if(agent===old.agent&&value===old.model){refreshPicker(true);return}
  const pending={agent,id,value,previous:old.chosen('thought_level')};
  if(old.create){
    t.choices=agent===old.agent&&t.choices.mode?{mode:t.choices.mode}:{};
    t.agent=agent;t.model=value;t.catalog=S.models.get(agent);
    if(value)trackPick(t,pending);
    previewModels(agent,value);
    composer()
  }else trackPick(t,pending,{op:'model',agent,model:value,thread:t.thread});
  refreshPicker(true)
}

function savedModels(){
  try{
    const value=JSON.parse(storage('localStorage',prefKey()+'.favoriteModels'));
    if(Array.isArray(value))return value.filter(pair=>Array.isArray(pair)&&pair.length===2)
  }catch{}
  return []
}
function toggleModelStar(agent,model){
  const a=activeOptions;
  const i=a.saved.findIndex(([id,value])=>id===agent&&value===model);
  if(i<0)a.saved.push([agent,model]);else a.saved.splice(i,1);
  storage('localStorage',prefKey()+'.favoriteModels',JSON.stringify(a.saved));
  refreshPicker()
}

function openOptions(t,kind,anchor){
  if(!t||!canWrite()||!connected()||anchor.disabled)return;
  if(activeOptions)closeOptions();
  closeSheet();
  const state=optionsOf(t);
  const a=activeOptions={owner:t,kind,anchor,saved:savedModels(),filter:state.agent,query:'',cursor:-1,fetched:new Set()};
  pickerPanel.className=kind;
  pickerPanel.setAttribute('aria-label',kind==='model'?'选择模型':'权限模式');
  anchor.setAttribute('aria-expanded','true');
  a.hint=el('small');
  const done=button('完成',()=>closeOptions(true),'done');
  pickerPanel.append(sheetHandle(pickerPanel,()=>closeOptions()),row(grow(title(kind==='model'?'模型':'权限模式'),a.hint),done));
  a.list=el('div',kind==='model'?'model-list scroll':'mode-list scroll');
  if(kind==='model'){
    a.rail=el('div','provider-rail');a.rail.setAttribute('role','tablist');a.rail.setAttribute('aria-label','模型来源');
    a.account=button('',()=>openQuota(a.filter),'bare account');
    a.account.hidden=!!t.onPick;
    a.find=input('搜索全部 Agent 的模型');a.find.type='search';a.find.setAttribute('aria-label','搜索模型');
    a.find.oninput=()=>{a.query=a.find.value.trim().toLowerCase();a.cursor=-1;refreshPicker(true)};
    a.list.setAttribute('role','listbox');a.list.setAttribute('aria-label','模型列表');
    a.levels=el('div','effort-pane');
    pickerPanel.append(a.rail,a.account,el('label','picker-search',icon('search'),a.find),a.list,a.levels);
    if(!state.create)requestOptions(t);
    else previewModels(state.agent,t.onPick?'':state.model)
  }else pickerPanel.append(a.list);
  pickerPanel.showModal();pickerPanel.focus({preventScroll:true});refreshPicker(true)
}
function changeModel(){openOptions(S.create||current(),'model',$('#model'))}

function visibleOption(panel,selector){
  const choice=panel.querySelector(selector);
  if(!choice)return;
  const r=choice.getBoundingClientRect(),box=panel.getBoundingClientRect();
  if(r.top<box.top||r.bottom>box.bottom)panel.scrollTop+=(r.top+r.bottom-box.top-box.bottom)/2;
  if(r.left<box.left||r.right>box.right)panel.scrollLeft+=(r.left+r.right-box.left-box.right)/2
}
function matchText(name,q){
  const label=span(name),at=q?name.toLowerCase().indexOf(q):-1;
  if(at>=0)label.replaceChildren(name.slice(0,at),el('strong','blue',name.slice(at,at+q.length)),name.slice(at+q.length));
  return label
}
function renderLevels(a,state){
  const prior=state.agent===a.effortAgent&&state.model===a.effortModel?a.levels.querySelector('.efforts'):null;
  const pick=a.owner.picking,pending=!!pick;
  // 无关的会话刷新不打断手势。切换模型或收到新配置时，以主机为准。
  if(prior?.classList.contains('sliding')&&!pending&&a.effortCatalog===state.catalog)return;
  const previous=prior?.scrollLeft||0;
  const before=prior?.slideFrom??prior?.querySelector('[aria-checked=true]')?.getBoundingClientRect().left;
  a.effortAgent=state.agent;a.effortModel=state.model;a.effortCatalog=state.catalog;
  const levels=flatOptions(state.fields.thought_level);
  const selected=pick?.id==='thought_level'?levels.find(o=>o.value===pick.value):state.chosen('thought_level');
  const speeds=flatOptions(state.fields._speed);
  a.levels.replaceChildren();
  if(levels.length){
    const items=el('div','slide-options');
    const strip=el('div','efforts'+(levels.length>5?' many':''),el('span','lens'),items);
    strip.setAttribute('role','radiogroup');strip.setAttribute('aria-label','思考程度');
    for(const opt of levels){
      const b=button(effortName(opt),()=>chooseOption('thought_level',opt.value),'bare effort-option');
      b.dataset.value=opt.value;
      b.setAttribute('role','radio');b.setAttribute('aria-checked',String(opt.value===selected?.value));
      if(opt.isDefault){b.classList.add('default');b.setAttribute('aria-description','默认档位')}
      b.disabled=pending;items.append(b)
    }
    const head=el('div','effort-header',el('b','','思考程度'),span(state.short+' · '+levels.length+' 档'));
    strip.previewLevel=index=>{
      strip.querySelectorAll('button').forEach((b,i)=>b.setAttribute('aria-checked',String(i===index)));
    };
    if(prior?.classList.contains('landing'))strip.classList.add('settling');
    a.levels.append(head,el('div','effort-track',strip));strip.scrollLeft=previous;
    visibleOption(strip,'[aria-checked=true]');
    // 给浮起的玻璃留出一圈空间，滚出轨道的档位文字在边缘淡出。
    strip.onscroll=()=>{
      strip.classList.toggle('fade-left',strip.scrollLeft>1);
      strip.classList.toggle('fade-right',strip.scrollLeft+strip.clientWidth<strip.scrollWidth-1)
    };
    strip.onscroll();
    const checked=strip.querySelector('[aria-checked=true]');
    if(before!=null&&checked)checked.style.setProperty('--effort-from',before-checked.getBoundingClientRect().left+'px')
  }else if(flatOptions(state.catalog).length){
    a.levels.append(el('p','no-level',state.catalog?.why||agentName(state.agent)+' 没有为这个模型提供思考等级。'))
  }
  if(speeds.length>1){
    const current=state.chosen('_speed')||speeds[0],on=current.value!==speeds[0].value;
    const fast=button('',()=>chooseOption('_speed',speeds[on?0:1].value),'bare fast-mode','bolt');
    fast.setAttribute('role','switch');fast.setAttribute('aria-label','快速模式');fast.setAttribute('aria-checked',String(on));
    fast.append(grow('快速模式',el('small','ell',(on?current:speeds[1]).description||state.fields._speed.description||'')),el('i','switch-track'));
    fast.disabled=pending;
    a.levels.append(fast)
  }
}
function refreshPicker(reset=false){
  const a=activeOptions;
  if(!a)return;
  const t=a.owner;
  if(!t.onPick&&t!==S.create&&t!==current()){closeOptions();return}
  const state=optionsOf(t),agent=state.agent;
  const hand=!state.create&&agent!==t.agent;
  a.hint.textContent=t.onPick?'选择后回到设置，点保存生效':state.create?'新会话用它开始，发第一条消息时才建会话':hand?
    '换给 '+agentName(agent)+'，发下一条消息时生效，选回 '+agentName(t.agent)+' 就撤销':
    running(t)?'正在运行，这一轮照旧，下一轮生效':'下一条消息生效';
  a.hint.className=hand?'blue':'';
  if(a.kind==='mode'){
    if(state.create)a.hint.textContent='从第一条消息生效，未选择时使用 Agent 默认权限';
    const modes=flatOptions(state.fields.mode);
    if(modes.length<2){closeOptions();return}
    a.list.replaceChildren(...modes.map(o=>{
      const [mark,name,detail]=permissionInfo(o);
      const selected=o.value===state.chosen('mode')?.value;
      const b=button('',()=>chooseOption('mode',o.value),'bare mode-option');
      b.append(pickerIcon(mark),grow(name,p(o.description||detail)));
      if(selected)b.append(icon('check'));
      b.setAttribute('aria-label',name);b.setAttribute('aria-pressed',String(selected));
      b.disabled=!!t.picking;return b
    }));
    return
  }
  const providers=S.agents.filter(p=>p.available);
  if(a.filter!=='*'&&!providers.some(p=>p.id===a.filter))a.filter=providers.find(p=>p.id===agent)?.id||providers[0]?.id||'*';
  const isSaved=(id,value)=>a.saved.some(([k,v])=>id===k&&value===v);
  const show=(id,name,mark)=>{
    const b=button('',()=>{
      a.filter=id;a.query=a.find.value='';a.cursor=-1;
      refreshPicker(true)
    },'bare');
    b.setAttribute('role','tab');b.setAttribute('aria-label',name);
    if(id!=='*')b.dataset.agent=id;
    b.setAttribute('aria-selected',String(a.filter===id));
    if(id===agent)b.classList.add('current');
    b.append(mark,name);
    if(providers.filter(p=>p.name===name).length>1)b.append(el('small','',id));
    return b
  };
  const left=a.rail.scrollLeft;
  a.rail.classList.toggle('searching',!!a.query);
  a.rail.replaceChildren(show('*','收藏',pickerIcon('star')),...providers.map(p=>show(p.id,p.name,providerMark(p.id))));
  a.rail.scrollLeft=left;
  if(reset)visibleOption(a.rail,'[aria-selected=true]');
  accountSummary(a.account,a.filter);
  const groups=[],rows=[];
  for(const p of providers){
    if(!a.query&&(a.filter==='*'?!a.saved.some(([id])=>id===p.id):a.filter!==p.id))continue;
    const home=p.id===agent;
    const catalog=home?state.catalog:S.models.get(p.id);
    if(!catalog&&!a.fetched.has(p.id)&&!t.picking){
      a.fetched.add(p.id);previewModels(p.id)
    }
    const choices=flatOptions(catalog);
    const group=[];
    if(!choices.length||t.onPick)choices.unshift({value:'',name:'使用 '+p.name+' 的默认模型'});
    for(const o of choices){
      const name=cleanOption(o),value=o.value,saved=isSaved(p.id,value);
      if(a.query&&!(p.name+' '+name+' '+value).toLowerCase().includes(a.query))continue;
      if(!a.query&&a.filter==='*'&&!saved)continue;
      const b=button('',()=>chooseOption('model',value,p.id),'bare model-option');
      b.setAttribute('role','option');b.setAttribute('aria-label',name);
      const selected=home&&value===state.model;
      b.setAttribute('aria-selected',String(selected));b.title=p.name+' · '+name;
      b.append(providerMark(p.id,value),matchText(name,a.query));
      if(selected)b.append(icon('check'));
      b.disabled=!!t.picking||!p.available;
      const item=el('div','model-row',b);
      if(value){
        const star=button('',()=>toggleModelStar(p.id,value),'bare favorite');
        star.setAttribute('aria-label',(saved?'取消收藏':'添加到收藏')+' '+name);
        star.setAttribute('aria-pressed',String(saved));star.append(pickerIcon('star'));item.append(star)
      }
      if(a.cursor===rows.length)item.classList.add('highlighted');
      rows.push(b);group.push(item);
      if(!value&&choices.length===1)group.push(el('p','default-only',p.name+' 没有列出可选的模型，由它自己决定用哪个。'))
    }
    if(!group.length)continue;
    if(a.query||a.filter==='*')groups.push(el('h3','model-group',providerMark(p.id),matchText(p.name,a.query)));
    groups.push(...group)
  }
  a.rows=rows;
  const offset=reset?0:a.list.scrollTop;
  a.list.replaceChildren(...groups);a.list.scrollTop=offset;
  if(!groups.length)a.list.append(el('div','model-empty',a.query?'没有匹配“'+a.query+'”的模型':'还没有收藏模型',
    a.query?null:p('点模型右边的 ☆，常用的会集中在这里')));
  if(!t.onPick)renderLevels(a,state);
  if(reset&&!a.query)visibleOption(a.list,'[aria-selected=true]')
}
pickerPanel.addEventListener('keydown',e=>{
  const a=activeOptions;
  if(!a||a.kind!=='model'||e.isComposing||e.keyCode===229)return;
  const rows=a.rows;
  if(e.target.closest('.efforts,.provider-rail')&&['ArrowLeft','ArrowRight'].includes(e.key)){
    e.preventDefault();
    const buttons=[...e.target.parentElement.querySelectorAll('button')];
    buttons[(buttons.indexOf(e.target)+(e.key==='ArrowLeft'?-1:1)+buttons.length)%buttons.length]?.focus()
  }else if(e.target===a.find&&rows.length){
    if(e.key==='Enter'){e.preventDefault();rows[Math.max(0,a.cursor)]?.click()}
    else if(e.key==='ArrowDown'||e.key==='ArrowUp'){
      e.preventDefault();
      a.cursor=(a.cursor+(e.key==='ArrowDown'?1:-1)+rows.length)%rows.length;
      rows.forEach((b,i)=>b.parentElement.classList.toggle('highlighted',i===a.cursor));
      rows[a.cursor].scrollIntoView({block:'nearest'})
    }
  }
});
