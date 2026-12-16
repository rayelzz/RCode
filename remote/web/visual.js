// 会话里只保留页面引用。受信任的外框管理主题、焦点和全屏，页面自行处理内部交互。
;(()=>{
'use strict'
const style=document.createElement('style')
style.textContent=[
'.rv-root{position:relative;min-width:0;isolation:isolate;--paper:var(--background,Canvas);--ink:var(--foreground,CanvasText);color:var(--ink);font:13px/1.5 -apple-system,system-ui,sans-serif}',
'.rv-root iframe{display:block;background:var(--paper);width:100%;border:0;outline:none}',
'.rv-root .rv-btn{display:inline-flex;align-items:center;justify-content:center;background:#23282eb8;backdrop-filter:blur(12px);border:1px solid #fff3;border-radius:8px;color:white;padding:0 7px;height:28px;min-height:28px;min-width:28px;font:13px/1 -apple-system,system-ui;cursor:pointer;box-sizing:border-box}',
'.rv-root .rv-btn:hover{background:#313841}.rv-root .rv-btn:disabled{opacity:.38;cursor:default}',
'.rv-root .rv-expand{opacity:0;transition:opacity .15s;position:absolute;z-index:1;top:8px;right:8px;padding:0;width:26px;height:26px}',
'.rv-root:hover .rv-expand,.rv-root:focus-within .rv-expand,.rv-root.rv-mobile .rv-expand{opacity:1}',
'.rv-root .rv-btn:focus-visible{outline:2px solid var(--ring,Highlight);outline-offset:2px}',
'.rv-root .rv-dialog{margin:auto;position:fixed;inset:0;color:white;background:transparent;border:0;box-shadow:none;padding:0;width:min(92vw,1176px);max-width:none;max-height:none;overflow:visible}',
'.rv-root .rv-dialog::backdrop{background:#070b12c9}',
'.rv-root .rv-dialog .rv-page{background:var(--paper);border-radius:10px;padding:16px;box-shadow:0 16px 60px #0004;max-height:min(86vh,calc(100vh - 160px));overflow:auto;overscroll-behavior:contain;box-sizing:border-box}',
'.rv-root .rv-close{position:absolute;right:0;top:-38px;font-size:19px}',
'.rv-root .rv-foot{display:flex;gap:5px;align-items:center;justify-content:center;margin-top:8px;color:white;white-space:nowrap}',
'.rv-root .rv-title{font-size:12px;overflow:hidden;text-overflow:ellipsis;margin-right:8px}',
'.rv-root .rv-failed{display:flex;justify-content:center;gap:8px;align-items:center;min-height:90px;color:var(--ink)}',
'.rv-root .rv-photo{display:block;max-width:100%;height:auto;margin:0 auto}',
'@media(pointer:coarse){.rv-root .rv-expand{opacity:1}}',
'@media(max-width:500px){.rv-root .rv-dialog .rv-page{padding:6px;max-height:calc(100dvh - 126px)}.rv-root .rv-dialog{width:97vw}}'
].join('\n')
document.head.append(style)
function element(tag,cls,label){
 const el=document.createElement(tag)
 if(cls)el.className='rv-'+cls
 if(label)el.textContent=label
 return el
}
function button(name,label,call){
 const b=element('button','btn',label)
 b.type='button';b.title=name;b.setAttribute('aria-label',name);b.onclick=call
 return b
}
function estimate(ref,width){
 const a=ref.heights
 if(!Array.isArray(a)||!a.length)return ref.height
 const at=w=>{const i=a.findIndex(pair=>pair[0]>=w)
   if(i<0)return a[a.length-1][1]
   return a[i][0]===w||!i?a[i][1]:Math.max(a[i][1],a[i-1][1])}
 return Math.max(80,Math.min(2000,at(width),at(728)>ref.height?ref.height:2000))
}
function mount(box,ref,opt){
 const native=opt.native,mobile=!!opt.mobile
 let theme=opt.theme,expanded=null,primary=null,closed=false,zoom=1
 box.classList.add('rv-root');box.classList.toggle('rv-mobile',mobile)
 const tell=(type,value)=>opt.signal?.(type,value)
 function post(frame){frame?.contentWindow?.postMessage({rcode:'theme',...theme},'*')}
 function apply(next){
  theme=next
  box.style.colorScheme=theme.appearance
  if(native)document.body.style.background=theme.variables?.['--background']||'Canvas'
  for(const [k,v] of Object.entries(theme.variables||{}))box.style.setProperty(k,v)
  post(primary);post(expanded?.querySelector('iframe'))
 }
 function frame(full){
  const e=element('iframe')
  e.title=ref.title
  e.name=JSON.stringify({rcode:'visual',...theme})
  e.setAttribute('sandbox','allow-scripts allow-forms')
  e.setAttribute('allow','fullscreen')
  e.referrerPolicy='no-referrer'
  e.loading=full||native?'eager':'lazy'
  e.style.height=full?estimate(ref,Math.min(innerWidth*.92-32,1144))+'px':
    native?'100vh':estimate(ref,box.clientWidth)+'px'
  e.onload=()=>{
   post(e)
   if(!native&&!full)setTimeout(()=>{if(primary===e&&!e.dataset.measured)fail('无法加载 '+ref.title)},2500)
  }
  if(opt.html!=null)e.srcdoc=opt.html
  else e.src=opt.url
  return e
 }
 const open=button('全屏查看','',()=>expand())
 open.classList.add('rv-expand')
 open.innerHTML='<svg width="15" height="15" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-linecap="round" stroke-linejoin="round" stroke-width="1.45"><path d="M9.8 2H14v4.2M6.2 14H2V9.8M14 2 9 7M2 14l5-5"/></svg>'
 function fail(msg){
  if(closed)return
  const f=element('div','failed',msg)
  f.append(button('重新加载','重试',load))
  box.replaceChildren(f);primary=null
  tell('height',90)
 }
 function load(){
  primary=frame(false)
  box.replaceChildren(primary,open)
 }
 function dismiss(){
  if(!expanded)return
  const d=expanded;expanded=null
  d.close();d.remove();zoom=1
  tell('expanded',false)
  if(native&&primary){
   const restore=()=>{
    if(closed||expanded||!primary)return
    primary.style.width='';primary.style.height='100vh';primary.style.visibility=''
    open.style.visibility=''
   }
   // 让原生窗口先恢复行宽，避免全屏宽度的高度通知把会话推离阅读位置。
   addEventListener('resize',restore,{once:true})
   setTimeout(()=>{removeEventListener('resize',restore);restore()},120)
  }
  open.focus({preventScroll:true})
 }
 function expand(image){
  if(expanded||closed)return
  const dialog=element('dialog','dialog')
  dialog.setAttribute('aria-label',ref.title)
  expanded=dialog
  if(native&&primary){
   primary.style.width=primary.offsetWidth+'px'
   primary.style.height=primary.offsetHeight+'px'
   primary.style.visibility=open.style.visibility='hidden'
  }
  const page=element('div','page'),body=element('div'),foot=element('div','foot')
  const close=button('关闭','×',dismiss);close.classList.add('rv-close')
  if(image){
   const img=element('img','photo');img.alt=ref.title;img.src=image
   body.append(img)
  }else body.append(frame(true))
  const adjust=n=>{
   zoom=Math.max(.5,Math.min(2,n))
   if('zoom' in body.style)body.style.zoom=zoom
   else{body.style.transform='scale('+zoom+')';body.style.transformOrigin='0 0';body.style.width=100/zoom+'%'}
   less.disabled=zoom<=.5;more.disabled=zoom>=2
   reset.textContent=Math.round(zoom*100)+'%'
  }
  const less=button('缩小','−',()=>adjust(zoom-.25)),more=button('放大','＋',()=>adjust(zoom+.25))
  const reset=button('重置缩放','100%',()=>adjust(1))
  foot.append(element('span','title',ref.title),less,reset,more)
  page.append(body)
  dialog.append(page,foot,close)
  dialog.addEventListener('cancel',e=>{e.preventDefault();dismiss()})
  dialog.addEventListener('click',e=>{if(e.target===dialog)dismiss()})
  box.append(dialog);tell('expanded',true);dialog.showModal()
  body.querySelector('iframe')?.focus({preventScroll:true})
 }
 function receive(event){
  const frame=event.source===primary?.contentWindow?primary:expanded?.querySelector('iframe')
  if(!frame||frame.contentWindow!==event.source||event.origin!=='null'||event.data?.rcode!=='visual')return
  const {type,value}=event.data
  if(type==='height'||type==='ready'){
   if(!Number.isFinite(value)||value<=0)return
   frame.dataset.measured='1'
   const h=Math.min(20000,Math.max(80,Math.ceil(value)))
   if(frame!==primary||!native)frame.style.height=(mobile&&frame===primary?Math.min(h,2000):h)+'px'
   if(frame===primary&&!(native&&expanded)){tell('height',h);if(type==='ready')tell('ready',true)}
   return
  }
  if(type==='innerScroll'&&frame===primary){tell(type,Number.isInteger(value)?value&15:0);return}
  if(document.activeElement!==frame)return
  if(type==='escape'){dismiss();return}
  if(navigator.userActivation?.isActive===false)return
  if(type==='link'&&typeof value==='string'&&/^https?:\/\//i.test(value)&&value.length<=8192){
   if(native)tell('link',value)
   else window.open(value,'_blank','noopener,noreferrer')
  }
  if(type==='image'&&typeof value==='string'&&/^(https?:\/\/|data:image\/)/i.test(value))expand(value)
  if(type==='key'&&['k','p','f',','].includes(value))tell('key',value)
 }
 addEventListener('message',receive)
 apply(theme);load()
 let observer
 if(mobile){
  observer=new ResizeObserver(()=>{if(primary&&!primary.dataset.measured)primary.style.height=estimate(ref,box.clientWidth)+'px'})
  observer.observe(box)
 }
 return {theme:apply,expand,close:dismiss,offset:y=>open.style.top=(Math.max(0,y)+8)+'px',
  destroy(){closed=true;dismiss();observer?.disconnect();removeEventListener('message',receive);box.replaceChildren()}}
}
window.RCodeVisual={mount,estimate}
})()
