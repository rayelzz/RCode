// 这段脚本只在隔离的预览进程运行。页面脚本始终在下层的沙箱里。
function measurePage(encoded,width,appearance,variables,finish){
  const source=new TextDecoder().decode(Uint8Array.from(atob(encoded),c=>c.charCodeAt(0)))
  const widths=width?[width]:[320,375,430,520,640,728,860,1000,1144]
  const heights=[],logs=[]
  let cursor=0
  function run(){
    if(cursor===widths.length)return
    const w=widths[cursor++]
    const el=document.createElement('iframe')
    el.sandbox='allow-scripts allow-forms'
    el.name=JSON.stringify({rcode:'visual',preview:true,appearance,variables})
    el.style='position:absolute;inset:0;border:0;display:block;height:800px;width:'+w+'px'
    el.srcdoc=source
    function receive(event){
      if(event.source!==el.contentWindow||event.data?.rcode!=='visual')return
      const {type,value}=event.data
      if(type==='console'&&logs.length<20&&['log','info','warning','error'].includes(value?.level)&&typeof value.text==='string'){
        logs.push({level:value.level,text:value.text.slice(0,500)})
      }
      if(type!=='ready'||!Number.isFinite(value)||value<=0)return
      removeEventListener('message',receive)
      const h=Math.ceil(value)
      heights.push([w,h])
      if(width){
        const capturedHeight=Math.min(h,4000)
        el.style.height=capturedHeight+'px'
        done({width,contentHeight:h,capturedHeight,consoleMessages:logs})
      }else{
        el.remove()
        if(heights.length===widths.length)done({heights:heights.sort((a,b)=>a[0]-b[0])})
        else run()
      }
    }
    addEventListener('message',receive)
    document.body.append(el)
  }
  function done(data){
    if(finish)finish(data)
    else window.webkit.messageHandlers.measured.postMessage(data)
  }
  for(let i=0;i<Math.min(3,widths.length);i++)run()
}
