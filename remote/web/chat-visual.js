// 保留同一条页面节点，后续流式文本不得重启已有的 iframe。
const visualRows=new Map(),appearanceQuery=matchMedia('(prefers-color-scheme: dark)');
function visualTheme(){
  const css=getComputedStyle(document.documentElement),variables={};
  for(const [key,name] of Object.entries({background:'bg',foreground:'text','muted-foreground':'sub',card:'sheet',
     popover:'sheet',border:'line',secondary:'soft',accent:'blue',primary:'primary',success:'green',warning:'amber',destructive:'red'}))
    variables['--'+key]=css.getPropertyValue('--'+name).trim();
  return {appearance:document.documentElement.dataset.theme||'light',variables}
}
appearanceQuery.addEventListener('change',()=>applyAppearance());
function releaseVisuals(keep){
  for(const [key,row] of visualRows){
    if(keep?.has(key))continue;
    row.watch?.disconnect();
    clearTimeout(row.release);
    row.render?.destroy();
    row.node.remove();
    visualRows.delete(key)
  }
}
function visualRow(node,item){
  const ref=item.visual,record={node};
  visualRows.set(ref.attachmentId,record);
  const url='/e/'+S.host.environment+'/v1/threads/'+S.current+'/visual?seq='+item.seq+'&attachment='+ref.attachmentId;
  node.style.minHeight=RCodeVisual.estimate(ref,node.clientWidth)+'px';
  const load=()=>{
    if(record.render)return;
    record.render=RCodeVisual.mount(node,ref,{url,theme:visualTheme(),mobile:matchMedia('(pointer:coarse),(max-width:600px)').matches});
    node.style.minHeight=''
  };
  if(!window.IntersectionObserver){load();return}
  record.watch=new IntersectionObserver(entries=>{
    if(visualRows.get(ref.attachmentId)!==record)return;
    for(const entry of entries){
      clearTimeout(record.release);
      if(entry.isIntersecting)load();
      else if(record.render)record.release=setTimeout(()=>{
        if(node.querySelector('dialog[open]')||node.contains(document.activeElement))return;
        node.style.minHeight=node.offsetHeight+'px';
        record.render.destroy();
        record.render=null
      },15000)
    }
  },{root:view,rootMargin:'600px'});
  record.watch.observe(node)
}
function replaceMessages(frag){
  const pages=frag.querySelectorAll('[data-visual]');
  if(!pages.length){releaseVisuals();view.replaceChildren(frag);return}
  releaseVisuals(new Set([...pages].map(n=>n.dataset.visual)));
  for(const child of [...view.children])if(!child.dataset.visual)child.remove();
  let before=view.firstElementChild;
  for(const node of [...frag.children]){
    const key=node.dataset.visual;
    if(key&&visualRows.has(key)){
      before=visualRows.get(key).node.nextElementSibling;
      continue
    }
    view.insertBefore(node,before);
    if(key)visualRow(node,S.items.get(+node.dataset.seq))
  }
}
