'use strict';
const space=$('#workspace');
let folderStack=[],folderViews=[],workspaceNo=0,lastChanges=null,changesTop=0;
const folderSearch=()=>space.querySelector('input[type=search]');
function openWorkspace(id,tab='changes'){
  const key=id||$('#filter').value||projectsByActivity()[0]?.project;
  leavePage();
  S.workProject=S.projects.has(key)?key:projectsByActivity()[0]?.project;
  if(!S.workProject){
    panel('work');space.hidden=false;$('#nav').replaceChildren();$('#work-project').hidden=true;
    space.replaceChildren(blank('请在工作主机添加项目'));return
  }
  goTab(tab==='messages'?'changes':tab)
}
function watchChatChanges(t){
  if(connected()&&prefs.navGit&&!t.side)write({op:'changes',root:root()})
}
function workBack(){
  const search=folderSearch();
  if(search?.value){search.value='';search.oninput();search.blur();return true}
  if(activeDiff&&lastChanges){showChanges(lastChanges);return true}
  if(S.tab==='files'&&space.querySelector('.file-head')){files(folderStack.at(-1)||'');return true}
  if(S.tab==='files'&&folderStack.length){folderStack.pop();files(folderStack.at(-1)||'');return true}
  if(S.tab==='term'&&term){goTab('term');return true}
  if(current()){goTab('messages');return true}
  return false
}
function goTab(next,restore=false,turn=0){
  if(!current()&&!S.workProject)return;
  if(next!=='messages'&&!connected()){notify('请等待重新连接');return}
  if(S.route==='chat'&&S.tab==='messages')draft().pos=view.scrollTop;
  if(!restore){endWorkspace();closeFind();stopSpeech();mentionVersion++;$('#commands').hidden=true}
  S.tab=next;
  if(!restore)S.workTurn=turn;
  space.hidden=next==='messages';
  if(next==='messages'){
    if(!current()){home();return}
    panel('chat');renderTopic();composer();renderAsk();watchChatChanges(current());
    if(draft().pos!=null){view.scrollTop=draft().pos;draft().pos=null}
    return
  }
  panel('work');
  const tabs=[['changes','改动'],['files','文件']];
  if(S.session.terminalView)tabs.push(['term','终端']);
  const nav=$('#nav');
  if(nav.querySelectorAll('button').length===tabs.length)selectSegment(nav,next);
  else{
    const strip=segment(tabs,next,key=>goTab(key),'工作区');
    strip.id='nav';nav.replaceWith(strip)
  }
  $('#work-back').hidden=!current();
  const pick=$('#work-project');
  pick.hidden=false;pick.disabled=!!current();
  pick.replaceChildren(projectBadge(project()),span(current()?threadTitle(current()):project().title),...current()?[]:[icon('down')]);
  pick.onclick=()=>projectPicker(S.workProject,id=>openWorkspace(id,next));
  if(next==='files'){
    if(!restore){folderStack=[];folderViews=[]}
    attempt(()=>files(folderStack.at(-1)||''));return
  }
  if(next==='changes'){
    space.replaceChildren(blank('正在读取改动…'));lastChanges=null;changesTop=0;
    write({op:'changes',root:root(),thread:S.current,turn:S.workTurn||0});return
  }
  if(next==='term'&&S.session.terminalView){
    if(restore&&term){attachTerm();return}
    space.replaceChildren(blank('正在读取终端…'));write({op:'term.list',root:root()})
  }
}
function endWorkspace(){
  workspaceNo++;activeDiff=null;
  if(term)disposeTerm();
  if((S.tab==='changes'||S.current&&S.tab==='messages')&&connected())write({op:'changes',root:'0'});
  space.replaceChildren()
}
function terminalList(slots){
  const list=el('div','stack scroll',p(S.host.label+' · '+(current()?.worktree||project()?.path||'')));
  for(const x of slots){
    const label={desktop:'Mac 已连接',remote:'其他设备正在控制',self:'正在控制'}[x.writer]||'空闲';
    list.append(menuItem('终端 '+(x.slot+1),'terminal',()=>startTerm(x.slot,x.writer,true),label))
  }
  if(canWrite()){
    const free=Array.from({length:8},(_,i)=>i).find(i=>!slots.some(s=>s.slot===i));
    if(free!=null)list.append(button(slots.length?'新建终端':'打开终端',()=>startTerm(free),'primary','terminal'))
  }else if(!slots.length)list.append(blank('这个工作区还没有运行中的终端'));
  list.append(p(canWrite()?'打开后先查看输出，需要输入时再接管。':'只读设备只能查看现有终端的输出。'));
  space.replaceChildren(list)
}
function workspaceEvent(v){
  if(v.op==='changes'){
    if(!v.turn&&v.root===root()&&current()){
      current().changeCount=v.files?.length||0;
      if(S.route==='chat')renderTopic()
    }
    if(S.tab==='changes'&&v.turn===(S.workTurn||0)&&v.root===(v.turn?S.current:root())){
      lastChanges=v;if(!activeDiff)showChanges(v)
    }
    return
  }
  if(v.op==='turnDiff'){
    if(S.tab==='changes'&&v.thread===S.current&&v.turn===S.workTurn&&v.name===activeDiff?.path){
      if(v.failed){notify('无法读取这一轮的差异');showChanges(lastChanges)}
      else showText(v.name,v.text,true,()=>showChanges(lastChanges))
    }
    return
  }
  if(v.op==='terminals'){
    if(S.tab==='term'&&!term&&v.root===root())terminalList(v.slots||[]);
    return
  }
  if(!term||v.root!==term.root||v.slot!==term.slot)return;
  if(v.op==='released'){term.writer='remote';termOffline();notify('控制权已转交，当前只查看输出');return}
  if(v.generation!==term.generation)return;
  if(v.op==='terminal-gone'){
    notify('终端已关闭，请重新选择');goTab('term');return
  }
  if(v.op==='lease'){
    term.writer='self';term.lease=v.lease;term.serial=0;term.x.options.disableStdin=false;
    term.control.textContent='正在控制';term.control.disabled=true;term.control.classList.add('good');
    termSend({op:'term.resize',cols:term.x.cols,rows:term.x.rows});
    term.x.focus();return
  }
  if(v.op==='exit'){
    termOffline();term.control.disabled=true;
    term.x.writeln('\r\n[终端已结束，退出码 '+v.code+'] '+(v.detail||''));return
  }
  if(v.op==='terminal'){
    const t=term;t.existing=true;
    const from=BigInt(v.offset),old=t.offset;
    const bytes=Uint8Array.from(atob(v.data),c=>c.charCodeAt(0));
    if(from>old)t.x.writeln('\r\n[早期输出已超出保留范围]');
    const skip=from>=old?0:Number(old-from);
    if(skip>=bytes.length)return;
    t.offset=from+BigInt(bytes.length);
    const offset=t.offset.toString(),gen=t.generation;
    t.x.write(bytes.subarray(skip),()=>{
      if(term===t&&gen===t.generation&&connected())write({op:'term.ack',root:t.root,slot:t.slot,generation:gen,offset})
    })
  }
}
async function files(id,pages=[]){
  const n=++workspaceNo;
  const target=root();
  space.replaceChildren(blank('读取目录…'));
  let result;
  const page=pages.at(-1),suffix=page?'?offset='+page.offset+'&stamp='+encodeURIComponent(page.stamp):'';
  try{result=await request('workspaces/'+target+'/files'+(id?'/'+id:'')+suffix)}
  catch(e){
    if(workspaceNo===n)space.replaceChildren(hint(e.message),button('返回目录',()=>files(folderStack.at(-1)||'')));
    return
  }
  if(n!==workspaceNo||target!==root())return;
  if(result.entries){
    const list=el('div','scroll');
    const search=input('搜索当前目录');search.type='search';
    function draw(){
      const q=search.value.trim().toLowerCase();
      const rows=el('div','group files-list');
      for(const entry of result.entries.filter(x=>x.name.toLowerCase().includes(q))){
        const b=button('',async()=>{
          folderViews[folderStack.length]={query:search.value,top:list.scrollTop};
          if(entry.folder){folderStack.push(entry.id);folderViews.length=folderStack.length}
          await files(entry.id)
        },'entry',entry.folder?'folder':'file');
        b.querySelector('svg').replaceWith(fileMark(entry.name,entry.folder));
        b.append(grow(entry.name));if(entry.folder)b.append(icon('next'));rows.append(b)
      }
      list.replaceChildren(rows.children.length?rows:blank('没有可显示的文件'));
      if(result.truncated)list.append(p('此目录只显示前 3,000 项。'))
    }
    search.oninput=draw;
    const path=el('div','path-trail grow'),parts=[project().title,...(result.name==='.'?[]:result.name.split('/'))];
    parts.forEach((name,depth)=>{
      if(depth)path.append(icon('next'));
      path.append(button(name,()=>{folderStack.length=depth;return files(folderStack.at(-1)||'')},'bare'))
    });
    space.replaceChildren(row(path,actionIcon('刷新目录','refresh',()=>files(folderStack.at(-1)||''))),search,list);
    path.scrollLeft=path.scrollWidth;
    const saved=folderViews[folderStack.length];
    search.value=saved?.query||'';
    draw();list.scrollTop=saved?.top||0
  }else{
    const back=()=>files(folderStack.at(-1)||'');
    if(result.binary){
      const large=result.size>S.session.maxUpload;
      space.replaceChildren(fileHeader(result.name,back),hint(large?'文件超过下载上限，请在电脑上打开。':'此格式暂不支持预览，可下载后打开。'));
      if(!large)space.append(downloadFile('workspaces/'+target+'/files/'+id,result.name.split('/').at(-1)))
    }else if(result.image){
      const image=Object.assign(el('img'),{src:result.image,alt:result.name});
      space.replaceChildren(fileHeader(result.name,back),el('div','image-preview scroll',image))
    }else{
      showText(result.name,result.text,false,back);
      if(page||result.next){
        const pre=space.querySelector('pre');
        if(pre)pre.style.counterReset='line '+(page?.line||0);
        const next={offset:result.next,stamp:result.stamp,line:(page?.line||0)+result.text.split('\n').length-1};
        space.append(row(page?button('上一段',()=>files(id,pages.slice(0,-1)),'bare','back'):null,grow(),
          el('small','','第 '+(pages.length+1)+' 段'),grow(),result.next?button('下一段',()=>files(id,[...pages,next]),'bare','next'):null));
        const copy=space.querySelector('[aria-label="复制内容"]');
        if(copy)copy.title='复制当前片段'
      }
    }
  }
}
const fileLabels={ts:'TS',tsx:'TS',js:'JS',jsx:'JS',mjs:'JS',json:'{}',md:'M↓',py:'Py',go:'Go',rs:'Rs',html:'<>',css:'#',c:'C',h:'H',sh:'>_',command:'>_',pdf:'PDF',csv:'CSV',zip:'ZIP',txt:'TXT',yaml:'Y',yml:'Y',sql:'DB'};
function fileMark(path,folder=false){
  if(folder)return icon('folder');
  const ext=path.split('.').at(-1).toLowerCase();
  const label=Object.hasOwn(fileLabels,ext)&&fileLabels[ext];
  if(!label)return icon('file');
  return el('span','file-mark ext-'+ext,label)
}
function usePath(name){
  if(!canWrite())return;
  returnToComposer();
  const d=draft();
  const ref=pathReference(name);
  textBox.value=d.text+(d.text&&!/\s$/.test(d.text)?' ':'')+ref+' ';
  textBox.dispatchEvent(new Event('input'));textBox.focus()
}
function fileHeader(name,back,text){
  const buttons=[actionIcon('返回','back',back),fileMark(name),grow(span(name))];
  if(text!=null)buttons.push(actionIcon('复制内容','copy',()=>copyText(text)));
  if(canWrite()&&!current()?.ask&&!current()?.archived)buttons.push(actionIcon('引用文件到会话','quote',()=>usePath(name)));
  return el('div','row file-head',...buttons)
}
function diffLines(lines,pre){
  const side=prefs.diffMode==='split';
  let left=[],right=[],oldLine=1,newLine=1;
  const flush=()=>{
    if(!left.length&&!right.length)return;
    const pairs=el('div','split-lines');
    for(let i=0;i<Math.max(left.length,right.length);i++)
      pairs.append(left[i]||el('span','line',' '),right[i]||el('span','line',' '));
    pre.append(pairs);left=[];right=[]
  };
  let started=false;
  for(const line of lines){
    if(!started&&/^(?:diff --git |index [0-9a-f]+\.\.|--- (?:a\/|old$|\/dev\/null)|\+\+\+ )/.test(line))continue;
    const chunk=line.match(/^@@ -(\d+)(?:,\d+)? \+(\d+)/);
    const type=line.startsWith('+')?' plus':line.startsWith('-')?' minus':chunk?' hunk':'';
    const node=el('span','line'+type,line||' ');
    if(chunk){
      started=true;oldLine=+chunk[1];newLine=+chunk[2]
    }else{
      node.dataset.line=type===' minus'?oldLine:newLine;
      if(type!==' plus')oldLine++;
      if(type!==' minus')newLine++
    }
    if(side&&type===' minus'){if(right.length)flush();left.push(node);continue}
    if(side&&type===' plus'){right.push(node);continue}
    flush();pre.append(node)
  }
  flush()
}
function fitDiffGesture(){
  const pre=$('#diff');
  if(pre)pre.classList.toggle('swipe-diff',pre.scrollWidth<=pre.clientWidth+1)
}
function diffTools(name,pre){
  const files=lastChanges?.files||[];
  const move=by=>{
    const index=files.findIndex(f=>f.path===name);
    if(index>=0&&files[index+by])attempt(()=>openDiff(files[index+by]))
  };
  pre.moveFile=move;
  fitDiffGesture();
  if(canWrite()&&!current()?.ask&&!current()?.archived&&!current()?.controlled){
    let line;
    pre.addEventListener('pointerdown',e=>{line=e.target.closest('[data-line]')},true);
    hold(pre,()=>{
      if(!line||!pre.contains(line))return;
      const at=name+':'+line.dataset.line,text=line.textContent;
      sheet(at,el('pre','',text),button('引用到对话',()=>{
        closeSheet();prefill(pathReference(name)+':'+line.dataset.line+'\n> '+text)
      },'primary','quote'))
    })
  }
  const hunks=[...pre.querySelectorAll('.hunk')];
  if(hunks.length>1){
    const jumps=Object.assign(el('input'),{type:'range',min:0,max:hunks.length-1,value:0});
    jumps.setAttribute('aria-label','定位改动块');
    const label=el('small','','1 / '+hunks.length);
    jumps.oninput=()=>{
      hunks[jumps.value].scrollIntoView({block:'start'});
      label.textContent=(Number(jumps.value)+1)+' / '+hunks.length
    };
    space.append(el('div','diff-jumps',jumps,label))
  }
}
// 仅对常见代码文件做词法着色，始终使用文本节点展示主机文件。
function sourceLine(line,highlight){
  const node=el('span','line');
  if(!highlight||!line||line.length>4096){node.textContent=line||' ';return node}
  const syntax=/(\/\/.*$|#.*$|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|\b(?:const|let|var|function|return|async|await|import|from|export|class|def|func|int|void|char|if|else|elif|for|while|switch|case|true|false|null|None|new|type|struct|package|interface)\b)/g;
  line.split(syntax).forEach((s,i)=>{
    if(i%2===0)node.append(s);
    else node.append(el('span',/^[#/]/.test(s)?'syntax-comment':/^['"]/.test(s)?'syntax-str':'syntax-key',s))
  });
  return node
}
function sourceView(name,text,line=0){
  const pre=el('pre'),lines=text.split('\n');
  const highlight=/\.(?:js|ts|jsx|tsx|mjs|py|go|rs|json|css|cpp|c|h|swift|java|sh|command|rb|yaml|yml)$/i.test(name);
  let index=0;
  const append=(count=500)=>{
    const end=Math.min(lines.length,index+count),batch=document.createDocumentFragment();
    for(;index<end;index++)batch.append(sourceLine(lines[index],highlight));
    pre.append(batch)
  };
  const target=line>0&&line<=lines.length?line:0;
  append(Math.max(500,target+30));
  if(target){
    const selected=pre.children[target-1];
    selected.classList.add('file-focus');
    requestAnimationFrame(()=>{if(selected.isConnected)selected.scrollIntoView({block:'center'})})
  }
  pre.onscroll=()=>{if(index<lines.length&&pre.scrollTop+pre.clientHeight>pre.scrollHeight-700)append()};
  return pre
}
function showText(name,text,diff,back){
  const pre=diff?el('pre'):sourceView(name,text),head=fileHeader(name,back,text);
  if(diff){
    const lines=text.split('\n');
    pre.id='diff';
    const split=prefs.diffMode==='split';
    head.append(actionIcon(split?'切换为统一差异':'切换为并排差异','right',()=>savePreference('diffMode',split?'unified':'split')));
    if(!text)pre.append(blank('没有符合条件的改动'));
    else diffLines(lines.slice(0,12000),pre);
    if(lines.length>12000)pre.append(el('span','line','仅显示前 12,000 行'))
  }else{
    if(/\.mdx?$/i.test(name)){
      const toggle=actionIcon('预览 Markdown','details',()=>{
        const shown=space.querySelector('.file-markdown');
        if(shown)shown.replaceWith(pre);
        else pre.replaceWith(el('div','file-markdown scroll',renderBody(text,pre,name.slice(0,name.lastIndexOf('/')+1))))
      });
      head.append(toggle)
    }
  }
  space.replaceChildren(head,pre);
  if(diff)diffTools(name,pre)
}
let activeDiff;
async function openDiff(file){
  if(!activeDiff)changesTop=space.querySelector('.scroll')?.scrollTop||0;
  const n=++workspaceNo;activeDiff=file;
  if(S.workTurn){
    space.replaceChildren(blank('正在读取第 '+S.workTurn+' 轮差异…'));
    write({op:'turnDiff',thread:S.current,turn:S.workTurn,data:file.id});return
  }
  const data=await request('workspaces/'+root()+'/diff/'+file.id+(prefs.hideWhitespace?'?ignoreWhitespace=1':''));
  if(workspaceNo===n)showText(data.name,data.text,true,()=>showChanges(lastChanges))
}
function refreshDiff(){if(activeDiff)attempt(()=>openDiff(activeDiff))}
function showChanges(v){
  if(!activeDiff)changesTop=space.querySelector('.scroll')?.scrollTop||0;
  activeDiff=null;workspaceNo++;
  const list=el('div','scroll'),group=el('div','group change-files');
  const entries=v.files||[];
  for(const file of entries){
    const b=button('',()=>openDiff(file),'entry');
    const path=file.path.split('/'),name=path.pop();
    b.append(fileMark(name),grow(span(name),path.length?el('small','ell',path.join('/')):null),
      el('small','good','+'+file.added),el('small','danger','−'+file.removed),icon('next'));
    if(file.staged)b.title='已暂存';
    group.append(b)
  }
  list.append(entries.length?group:blank(v.failed?'无法读取 Git 改动，请检查仓库。':'工作区没有改动'));
  const count=key=>entries.reduce((sum,item)=>sum+(Number(item[key])||0),0);
  const label=v.turn?'第 '+v.turn+' 轮':current()?.branch||'工作区';
  const summary=row(grow(span(label+' · '+entries.length+' 个文件')),el('b','good','+'+count('added')),el('b','danger','−'+count('removed')),
    actionIcon('差异设置','sort',()=>openSettings('diff')),actionIcon('刷新','refresh',()=>goTab('changes',false,v.turn)));
  if(v.turn)list.prepend(button('查看当前工作区',()=>goTab('changes'),'bare','changes'));
  if(entries.length&&canWrite()&&!current()?.ask&&!current()?.archived&&!current()?.controlled)
    list.append(button('让 Agent 提交',()=>prefill('请检查当前工作区的改动并提交。'),'bare full','agent'));
  space.replaceChildren(summary,list);list.scrollTop=changesTop
}
function returnToComposer(){
  if(current())goTab('messages');else createThread(S.workProject);
  textBox.focus({preventScroll:true})
}
function prefill(text){
  returnToComposer();
  textBox.value=[textBox.value,text].filter(Boolean).join('\n');
  textBox.dispatchEvent(new Event('input'))
}

let term=null;
function termSend(data){
  if(!term?.lease||!connected())return;
  write({...data,root:term.root,slot:term.slot,generation:term.generation,lease:term.lease,serial:String(++term.serial)})
}
function termData(text){
  if(!term?.lease||!connected())return;
  const emit=value=>{
    const bytes=new TextEncoder().encode(value);
    if(bytes.length>32768){notify('一次最多发送 32 KiB');return}
    termSend({op:'term.input',data:btoa(String.fromCharCode(...bytes))})
  };
  if(text.length>1&&/[\r\n]/.test(text)){
    const lease=term.lease;
    sheet('确认多行粘贴',p(S.host.label+' · '+project().title),el('pre','',text),
      button('粘贴到终端',()=>{closeSheet();if(term?.lease===lease)emit(text)},'primary'));
    return
  }
  if(term.ctrl&&text.length===1){
    const code=text.toUpperCase().charCodeAt(0);
    if(code>=64&&code<=95)text=String.fromCharCode(code-64);
    term.ctrl=false;term.ctrlBtn.classList.remove('on')
  }
  emit(text)
}
function termOffline(){
  if(!term)return;
  term.lease='';term.serial=0;term.ctrl=false;term.ctrlBtn.classList.remove('on');
  term.x.options.disableStdin=true;
  term.control.textContent='接管输入';term.control.classList.remove('good');term.control.disabled=!connected()
}
function fitTerm(){
  if(!term)return;
  requestAnimationFrame(()=>{
    if(!term||S.tab!=='term')return;
    term.fit.fit()
  })
}
function attachTerm(){
  const t=term;
  if(!t||!connected())return;
  termOffline();t.generation=crypto.getRandomValues(new Uint32Array(1))[0]%1000000000+1;
  t.fit.fit();
  write({op:t.existing?'term.view':'term.open',id:randomID(),root:t.root,slot:t.slot,cols:t.x.cols,rows:t.x.rows,generation:t.generation,offset:String(t.offset)})
}
let terminalScripts;
function loadScript(path){
  return new Promise((resolve,reject)=>{
    const tag=document.createElement('script');
    tag.src=path;tag.onload=resolve;tag.onerror=()=>reject(Error('终端组件暂时无法加载，请重试'));
    document.head.append(tag)
  })
}
async function startTerm(slot=0,writer='',existing=false){
  if(!connected()||term||!S.session.terminalView||!canWrite()&&!existing)return;
  const requested=root(),openButton=space.querySelector('button.primary');
  if(openButton){openButton.disabled=true;openButton.textContent='正在加载终端…'}
  try{
    if(!terminalScripts)terminalScripts=Promise.all([loadScript('/vendor/xterm.js'),loadScript('/vendor/addon-fit.js')]);
    await terminalScripts
  }catch(e){
    terminalScripts=null;
    if(openButton){openButton.disabled=false;openButton.textContent='重新加载终端'}
    throw e
  }
  if(S.tab!=='term'||term||!connected()||root()!==requested)return;
  const box=el('div','shellbox'),keys=el('div','keys glass');
  const ctrlBtn=button('Ctrl',()=>{term.ctrl=!term.ctrl;ctrlBtn.classList.toggle('on',term.ctrl);term.x.focus()});
  keys.hidden=!prefs.termKeys||!canWrite();keys.append(ctrlBtn);
  for(const [name,code] of [['Esc','\x1b'],['Tab','\t'],['↑','\x1b[A'],['↓','\x1b[B'],['←','\x1b[D'],['→','\x1b[C'],['|','|'],['~','~'],['/','/'],['回车','\r']]){
    keys.append(button(name,()=>{if(!term.lease){notify('请先接管输入');return}termData(code);term.x.focus()}))
  }
  const control=button('接管输入',()=>{
    if(!term||!connected()||!canWrite())return;
    const target=term;
    const take=()=>{
      closeSheet();
      if(term===target&&connected())write({op:'term.claim',root:term.root,slot:term.slot,generation:term.generation})
    };
    if(term.writer&&term.writer!=='self')sheet('接管终端输入？',p((term.writer==='desktop'?'Mac':'另一台设备')+' 已连接，接管后由此设备输入。'),
      button('接管',take,'primary'),button('取消',closeSheet,'bare'));
    else take()
  },'bare');
  control.hidden=!canWrite();
  const cwd=current()?.worktree||project()?.path||'';
  space.replaceChildren(row(actionIcon('终端列表','back',()=>goTab('term')),grow(span(S.host.label+' · '+cwd)),control),box,keys);
  const x=new Terminal({disableStdin:true,allowProposedApi:false,fontFamily:'Menlo, monospace',fontSize:Number(prefs.termFont),
    cursorBlink:prefs.termBlink,scrollback:Number(prefs.termScroll),theme:{background:'#14181e',foreground:'#e5eaf3',cursor:'#9fc2ff'}});
  const fit=new FitAddon.FitAddon();
  x.loadAddon(fit);x.open(box);
  x.parser.registerOscHandler(52,()=>true);
  term={x,fit,ctrlBtn,control,slot,existing,writer,root:root(),serial:0,generation:0,lease:'',offset:0n};
  x.onData(termData);
  x.onResize(({cols,rows})=>termSend({op:'term.resize',cols,rows}));
  attachTerm()
}
function disposeTerm(){
  if(!term)return;
  if(connected())write({op:'term.detach',root:term.root,slot:term.slot,generation:term.generation});
  term.x.dispose();term=null
}

function refreshFiles(d){
  if((S.create||S.current)&&draft()===d)composer()
}
async function resizeUpload(data){
  if(!window.createImageBitmap||!/^image\/(png|jpeg|webp)$/.test(data.type))return data;
  const image=await createImageBitmap(data);
  try{
    const scale=2000/Math.max(image.width,image.height);
    if(scale>=1)return data;
    const canvas=el('canvas');
    canvas.width=Math.max(1,Math.round(image.width*scale));canvas.height=Math.max(1,Math.round(image.height*scale));
    canvas.getContext('2d').drawImage(image,0,0,canvas.width,canvas.height);
    const blob=await new Promise(resolve=>canvas.toBlob(resolve,data.type,.9));
    return blob&&blob.type===data.type?new File([blob],data.name,{type:data.type,lastModified:data.lastModified}):data
  }finally{image.close()}
}
function releaseFile(file){
  file.removed=true;
  if(file.preview){URL.revokeObjectURL(file.preview);file.preview=''}
}
function pasteFiles(e,d,workspace,thread){
  const files=e.clipboardData?.files;
  if(!files?.length||!connected()||!canWrite())return;
  e.preventDefault();addFiles(d,files,workspace,thread)
}
function addFiles(d,selection,workspace,thread){
  for(const data of selection){
    if(data.size>S.session.maxUpload||d.files.length>=12){notify('每次最多 12 个文件，单个文件最多 32 MiB');break}
    if(d.files.some(f=>f.data.name===data.name&&f.data.size===data.size&&f.data.lastModified===data.lastModified))continue;
    const file={data,root:workspace,thread,offset:0,scope:S.scope,resize:prefs.scaleImages};
    if(/^image\/(png|jpeg|gif|webp)$/.test(data.type))file.preview=URL.createObjectURL(data);
    d.files.push(file);
    if(thread!=='0'&&!d.guard)d.guard=current()?.guard;
    upload(d,file)
  }
  refreshFiles(d)
}
function showFiles(d){
  const box=$('#attachments');
  box.hidden=!d.files.length;
  box.replaceChildren(...d.files.map(file=>{
    const suffix=file.complete?'':file.failed?' · 重试':' · '+Math.floor(file.offset*100/Math.max(1,file.data.size))+'%';
    const b=button('',()=>{
      const remove=()=>{
        releaseFile(file);
        if(file.id&&!file.complete)request('uploads/'+file.id,'DELETE').catch(()=>{});
        d.files=d.files.filter(f=>f!==file);closeSheet();composer()
      };
      sheet(file.data.name,file.preview?Object.assign(el('img','attachment-full'),{src:file.preview,alt:file.data.name}):null,p(file.complete?'已上传到 '+S.host.label:file.failed||'正在上传'),
        file.failed?button('重试上传',()=>{closeSheet();upload(d,file)},'primary'):null,button('移除附件',remove,'danger'))
    },file.failed?'danger':'');
    if(file.preview)b.append(Object.assign(el('img','attachment-preview'),{src:file.preview,alt:''}));
    b.append(span(file.data.name),suffix,icon('close'));
    return b
  }))
}
// 网关同时只接受三路上传。同批多选时先保留所有文件的位置，按空闲通道逐个发送。
const uploadQueue=[];
let uploading=0;
function upload(d,file){
  if(file.active||file.removed||file.complete||!connected())return;
  file.active=true;file.failed='';
  uploadQueue.push({d,file});
  startUploads()
}
function startUploads(){
  while(uploading<3&&uploadQueue.length){
    const {d,file}=uploadQueue.shift();
    uploading++;
    uploadFile(d,file).finally(()=>{uploading--;startUploads()})
  }
}
async function uploadFile(d,file){
  const valid=()=>!file.removed&&file.scope===S.scope&&connected();
  try{
    if(!valid())return;
    if(file.resize){
      try{file.data=await resizeUpload(file.data)}catch{/* 原图仍可上传。 */}
      file.resize=false
    }
    if(!valid())return;
    if(!file.sha){
      const bytes=await file.data.arrayBuffer();
      const digest=await crypto.subtle.digest('SHA-256',bytes);
      file.sha=Array.from(new Uint8Array(digest),x=>x.toString(16).padStart(2,'0')).join('')
    }
    if(!valid())return;
    if(!file.id){
      const record=await request('uploads','POST',{name:file.data.name,size:file.data.size,sha256:file.sha,root:file.root,thread:file.thread});
      file.id=record.id
    }else{
      const record=await request('uploads/'+file.id);
      file.offset=record.offset;
      if(record.complete){file.complete=true;return}
    }
    while(valid()&&file.offset<file.data.size){
      const chunk=file.data.slice(file.offset,file.offset+64*1024);
      const reply=await request('uploads/'+file.id,'PUT',chunk,{'Upload-Offset':String(file.offset)});
      file.offset=reply.offset;
      refreshFiles(d)
    }
    if(!valid())return;
    const end=await request('uploads/'+file.id+'/finish','POST',{});
    file.complete=!!end.complete;
  }catch(e){
    file.failed=e.status?e.message:'网络中断，恢复后可继续';
    if(e.status===404||e.status===409&&e.offset==null){file.id='';file.offset=0}
  }finally{
    file.active=false;
    refreshFiles(d)
  }
}
function resumeFiles(){
  const drafts=[...S.drafts.values()];
  for(const d of drafts)for(const file of d.files)if(!file.complete)upload(d,file)
}
function bindFiles(){
  textBox.addEventListener('paste',e=>{if(!draft().edit)pasteFiles(e,draft(),root(),S.current||'0')});
  let selection;
  const pick=id=>{
    selection={draft:draft(),workspace:root(),thread:S.current||'0',scope:S.scope};
    closeSheet();$('#'+id).click()
  };
  $('#attach').onclick=()=>sheet('添加',p(project()?.title+' · 每个文件最多 32 MiB'),
    menuItem('拍照','camera',()=>pick('camera')),menuItem('相册','image',()=>pick('album')),menuItem('文件','folder',()=>pick('picker')),
    menuItem('斜杠命令','command',()=>{
      closeSheet();textBox.focus();textBox.setRangeText('/',0,0,'end');textBox.dispatchEvent(new Event('input'))
    }));
  for(const picker of [$('#picker'),$('#camera'),$('#album')]){
    picker.onchange=()=>{
      const target=selection||{scope:S.scope,draft:draft(),workspace:root(),thread:S.current||'0'};
      if(target.scope===S.scope&&canWrite()&&connected())addFiles(target.draft,picker.files,target.workspace,target.thread);
      picker.value='';selection=null
    }
  }
}

// @ 选择只沿用服务端返回的目录标识，路径文字不作为文件接口的地址。
const pathReference=name=>'@'+(/[\s"\\]/.test(name)?JSON.stringify(name):name);
let mentionTimer,mentionVersion=0;
function fileSuggestions(field,box,target){
  clearTimeout(mentionTimer);
  const version=++mentionVersion,at=field.selectionStart;
  const match=field.value.slice(0,at).match(/(?:^|\s)@([^@\s"]*)$/);
  if(!match||!target||!connected()||!canWrite())return false;
  const scope=S.scope,original=field.value;
  const parts=match[1].split('/'),q=parts.pop().toLowerCase();
  if(parts.some(x=>!x||x==='..'||x==='.')||parts.length>16)return false;
  const valid=()=>version===mentionVersion&&field.isConnected&&field.value===original&&S.scope===scope&&connected();
  mentionTimer=setTimeout(async()=>{
    try{
      let path='',id='';
      for(;;){
        const result=await request('workspaces/'+target+'/files'+(id?'/'+id:''));
        if(!valid())return;
        if(!parts.length){
          const options=result.entries.filter(e=>e.name.toLowerCase().includes(q)).slice(0,24);
          box.replaceChildren(...options.map(entry=>{
            const select=()=>{
              if(!valid())return;
              const name=path+entry.name;
              const more=entry.folder&&!/[\s"@]/.test(name);
              const token=more?'@'+name+'/':pathReference(name)+' ';
              field.setRangeText(token,at-match[1].length-1,at,'end');
              field.focus();field.dispatchEvent(new Event('input'))
            };
            const b=menuItem(entry.name,entry.folder?'folder':'file',select,entry.folder?'进入目录':path);
            b.onpointerdown=e=>e.preventDefault();return b
          }));
          box.hidden=!options.length;return
        }
        const next=parts.shift();
        const folder=result.entries.find(e=>e.folder&&e.name===next);
        if(!folder)return;
        path+=next+'/';id=folder.id
      }
    }catch{if(valid())box.hidden=true}
  },145);
  return true
}
