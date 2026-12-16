'use strict';
// 链接中的路径只用于在已授权的目录列表中匹配。发给网关的始终是它签发的文件编号。
const fileListings=new Map();
function workspaceFile(source,base=''){
  let path=source.replace(/\\([()])/g,'$1').replace(/^file:\/\/(?:localhost)?(?=\/)/i,'');
  const pos=path.match(/(?:#L(\d+)(?:C\d+)?(?:-L?\d+)?|:(\d+)(?::\d+)?(?:-\d+)?)$/i);
  if(pos)path=path.slice(0,-pos[0].length);
  try{path=decodeURIComponent(path)}catch{}
  if(!path||/^(?:[a-z][\w+.-]*:|\/\/|~\/|#)|[\\\r\n\0]/i.test(path))return;
  const t=current(),p=project();
  let id=base.id||root(),dir=base.dir||t?.worktree||p?.path,parts=(base.path??base).split('/').filter(Boolean);
  if(path.startsWith('/')){
    dir=[t?.worktree,p?.path].find(d=>d&&path.startsWith(d+'/'));
    if(!dir)return;
    id=dir===t?.worktree?root():p.root;
    path=path.slice(dir.length+1);parts=[]
  }
  for(const part of path.split('/')){
    if(part==='..'){if(!parts.length)return;parts.pop()}
    else if(part&&part!=='.')parts.push(part)
  }
  if(!id||!parts.length||parts.length>64)return;
  return {id,dir,parts,name:parts.at(-1),line:Number(pos?.[1]||pos?.[2]||0),position:pos?.[0]||''}
}
async function workspaceFileURL({id,parts},scope){
  const rootURL='workspaces/'+id+'/files';
  let url=rootURL;
  for(const [i,name] of parts.entries()){
    if(scope!==S.scope)throw Error('授权已变化');
    const key=scope+':'+url;
    if(!fileListings.has(key))fileListings.set(key,request(url).finally(()=>fileListings.delete(key)));
    const {entries}=await fileListings.get(key);
    const child=entries?.find(e=>e.name===name)||entries?.find(e=>e.name.normalize()===name.normalize());
    if(!child||i<parts.length-1&&!child.folder)throw Error('文件不存在或当前设备无权访问');
    url=rootURL+'/'+child.id
  }
  if(scope!==S.scope)throw Error('授权已变化');
  return url
}
function fileButton(file,label,cls='chat-file'){
  const b=button('',()=>openChatFile(file),cls);
  b.append(fileMark(file.name),span(file.name));
  if(file.position)b.append(el('small','',file.position));
  b.title=label||file.name;
  return b
}
function markdownFile(label,source,base,code=false){
  const file=workspaceFile(source,base);
  // 普通表达式（如 obj.name、1.2）仍按代码显示。明确的 Markdown 链接不限制扩展名。
  if(code){
    if(!file||/[\n\t*|<>$;`]/.test(source))return;
    const name=file.name,ext=name.split('.').at(-1).toLowerCase();
    const known=Object.hasOwn(fileLabels,ext)||/^(?:jpeg|jpg|webp|png|gif|mdx|docx?|xlsx?|pptx?|swift|java|cpp|toml|xml|log|svg|tsv)$/i.test(ext);
    if(!/^(?:README|Dockerfile|Makefile)$/i.test(name)&&!(name.includes('.')&&(known||source.includes('/'))))return
  }
  if(file)return fileButton(file,label);
  if(/^[a-z][\w+.-]*:/i.test(source)&&!/^file:/i.test(source))return el('span','',label);
  return button(label||source.split('/').at(-1)||'文件',()=>sheet(label||'文件',
    hint('不在当前工作区，无法在手机上预览。'),button('复制路径',()=>copyText(source))),'chat-file','file')
}
function downloadFile(url,name){
  const scope=S.scope;
  const download=button('下载',async()=>{
    const blob=await request(url+(url.includes('?')?'&':'?')+'download=1');
    if(!download.isConnected||scope!==S.scope||!(blob instanceof Blob))return;
    const href=URL.createObjectURL(blob);
    const link=Object.assign(el('a'),{href,download:name});
    document.body.append(link);link.click();link.remove();
    setTimeout(()=>URL.revokeObjectURL(href),30000)
  },'bare','download');
  return download
}
function openChatFile(file){
  const {name,line,position,parts}=file,scope=S.scope,thread=S.current;
  const path=parts?.join('/'),body=el('div','chat-file-body'),actions=el('div','row file-actions');
  const currentView=()=>body.isConnected&&$('#sheet').open&&scope===S.scope&&thread===S.current;
  sheet(name+(position||''),body,actions);
  $('#sheet').classList.add('file-view','full-sheet');
  const pages=[];
  async function load(){
    body.replaceChildren(hint('正在读取文件…'));
    actions.replaceChildren();
    if(path){
      actions.append(button('复制相对路径',()=>copyText(path+(position||'')),'bare'));
      if(file.dir)actions.append(button('复制完整路径',()=>copyText(file.dir+'/'+path+(position||'')),'bare'))
    }
    try{
      const url=file.url||await workspaceFileURL(file,scope);
      if(!currentView())return;
      const page=pages.at(-1),suffix=page?(url.includes('?')?'&':'?')+'offset='+page.offset+'&stamp='+encodeURIComponent(page.stamp):'';
      const result=await request(url+suffix);
      if(!currentView())return;
      if(result.image){viewImage(result.image,name);return}
      if(result.entries){
        body.replaceChildren(...result.entries.map(e=>fileButton({...file,name:e.name,parts:[...parts,e.name],line:0,position:''},e.name,'entry')));
        if(!result.entries.length)body.append(hint('空目录'));
        return
      }
      const large=result.size>S.session.maxUpload;
      if(!large)actions.append(downloadFile(url,name));
      if(result.binary){body.replaceChildren(hint(large?'文件超过下载上限，请在电脑上打开。':'此格式暂不支持预览，可下载后打开。'));return}
      const text=result.text,offset=page?.line||0;
      const pre=sourceView(name,text,(line||0)-offset);
      pre.style.counterReset='line '+offset;
      actions.prepend(actionIcon('复制内容','copy',()=>copyText(text)));
      if(/\.mdx?$/i.test(name)&&!line&&path&&prefs.markdown&&!page&&!result.next){
        const base={dir:file.dir,id:file.id,path:parts.slice(0,-1).join('/')};
        const rendered=el('div','file-markdown',renderBody(text,pre,base));
        body.replaceChildren(rendered);
        const toggle=button('源码',()=>{
          const showing=body.contains(rendered);
          body.replaceChildren(showing?pre:rendered);toggle.textContent=showing?'预览':'源码'
        },'bare');
        actions.prepend(toggle)
      }else body.replaceChildren(pre);
      if(page)actions.append(button('上一段',()=>{pages.pop();return load()},'bare','back'));
      if(result.next)actions.append(button('下一段',()=>{
        pages.push({offset:result.next,stamp:result.stamp,line:offset+text.split('\n').length-1});
        return load()
      },'bare','next'))
    }catch(e){
      if(currentView()){
        const why=!S.online?'主机离线，重新连接后可重试。':e instanceof TypeError?'无法读取文件，请重试。':e.message;
        body.replaceChildren(hint(why),button('重试',load))
      }
    }
  }
  return load()
}
