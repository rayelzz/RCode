'use strict';
const messageImages=new WeakMap();
async function decodeChatImage(result){
  if(!result.image)throw Error('不支持的图片格式');
  const img=new Image();
  img.src=result.image;
  await img.decode();
  return img
}
function viewImage(src,label,tile){
  const img=Object.assign(el('img'),{src,alt:label,draggable:false});
  const pane=el('div','photo-pane',img);
  const zoom=button('放大',()=>{
    const large=pane.classList.toggle('zoomed');
    zoom.textContent=large?'适应屏幕':'放大'
  },'bare');
  const grid=tile?.closest('.photo-grid');
  const photos=grid?[...grid.children]:[];
  if(photos.length>1){
    let index=photos.indexOf(tile);
    const prev=actionIcon('上一张','back',()=>move(-1)),next=actionIcon('下一张','next',()=>move(1));
    const count=el('small');
    function move(by){
      const cell=photos[index+by];if(!cell)return;
      const photo=cell.querySelector('img');
      if(!photo){notify('这张图片尚未加载完成');return}
      index+=by;
      img.src=photo.src;img.alt=photo.alt;
      count.textContent=(index+1)+' / '+photos.length;
      prev.disabled=!index;next.disabled=index===photos.length-1;
      pane.classList.remove('zoomed');zoom.textContent='放大'
    }
    pane.movePhoto=move;
    sheet('查看图片',pane,row(prev,count,next,grow(),zoom));
    move(0)
  }else sheet(label,pane,zoom);
  $('#sheet').classList.add('photo-view','full-sheet')
}
function markdownImage(alt,source,owner,base){
  const label=alt||'图片';
  if(/^https?:\/\//i.test(source))return Object.assign(el('a','',label+' ↗'),{href:source,target:'_blank',rel:'noopener noreferrer'});
  const location=workspaceFile(source,base),scope=S.scope;
  if(!location)return el('span','muted',label+' · 不在当前工作区');
  return imageButton(owner,JSON.stringify([scope,location]),label,async()=>request(await workspaceFileURL(location,scope)))
}
// 同一条消息可有 12 个附件，分批取图，给发送和审批留出连接。
const imageLoads=Array.from({length:3},()=>Promise.resolve());
function appendSentAttachments(node,item,body){
  const thread=S.current,scope=S.scope;
  const count=item.attachments.filter(a=>a.image).length;
  const files=el('div','sent-images');
  // 在取图前排好每一格。混发的普通文件留在正文下方，失败重试也不改变图片顺序。
  const grid=count>1?el('div','sent-images photo-grid'):null;
  if(grid){
    grid.dataset.count=count;
    node.append(grid)
  }
  if(!grid||item.text?.trim())node.append(body);
  let index=0;
  for(const {id,name,image} of item.attachments){
    const url='threads/'+thread+'/attachment?seq='+item.seq+'&attachment='+id;
    if(!image){files.append(fileButton({name,url},name,'chat-file sent-file'));continue}
    const tile=imageButton(item,scope+':'+url,'图片 '+(++index),()=>{
      const load=imageLoads.shift().then(()=>{
        if(scope!==S.scope||thread!==S.current||S.items.get(item.seq)!==item)throw Error('消息已变化');
        return request(url)
      });
      imageLoads.push(load.then(()=>{},()=>{}));
      return load
    });
    (grid||files).append(tile)
  }
  if(files.childElementCount)node.append(files)
}
function imageButton(owner,key,label,loader){
  const scope=S.scope;
  if(!messageImages.has(owner))messageImages.set(owner,new Map());
  const cache=messageImages.get(owner);
  const b=button('',()=>{cache.delete(key);return load()},'chat-image');
  function show(img){
    const keep=view.contains(b)&&prefs.follow&&atBottom();
    b.replaceChildren(Object.assign(img.cloneNode(),{alt:label}),icon('expand'));
    b.disabled=false;b.setAttribute('aria-label','查看大图 · '+label);
    b.onclick=()=>viewImage(img.src,label,b);
    if(keep)view.scrollTop=view.scrollHeight
  }
  async function load(){
    if(!b.isConnected||scope!==S.scope)return;
    b.disabled=true;b.replaceChildren(icon('image'),span('正在加载图片…'));
    if(!cache.has(key))cache.set(key,loader().then(decodeChatImage));
    try{
      const img=await cache.get(key);
      if(!b.isConnected||scope!==S.scope)return;
      img.width=img.naturalWidth;img.height=img.naturalHeight;
      cache.set(key,img);show(img)
    }catch(e){
      if(!b.isConnected)return;
      b.disabled=false;
      b.replaceChildren(icon('image'),span((e.status===422?e.message:label+' · 加载失败')+' · 重试'))
    }
  }
  const saved=cache.get(key);
  if(saved instanceof Image)show(saved);
  else{
    b.disabled=true;b.append(icon('image'),span(label));
    if(window.IntersectionObserver){
      const observer=new IntersectionObserver(([entry])=>{
        if(!b.isConnected||entry.isIntersecting){observer.disconnect();if(entry.isIntersecting)load()}
      },{rootMargin:'400px'});
      observer.observe(b)
    }else requestAnimationFrame(load)
  }
  return b
}
