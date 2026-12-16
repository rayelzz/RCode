'use strict';
// 在选择栏上按手指位置切换。在空白处从当前项开始，向左翻到下一项，向右返回。
function bindSlides(){
  const app=$('#app');
  const clamp=(n,min,max)=>Math.max(min,Math.min(max,n));
  let drag,frame=0,blockClick=false;
  function interrupted(d){
    return !S.session||d.dialog!==$('dialog[open]')||!d.dialog&&S.route==='chat'&&!getSelection()?.isCollapsed
  }
  function lift(d){
    const {bar,items}=d;
    if(!bar.isConnected||!S.session||!items.offsetWidth)return;
    if(bar.id==='tabs')$('#dock').classList.remove('mini');
    bar.classList.remove('landing');
    bar.classList.add('sliding');
    d.refract=slideGlass(bar,items)
  }
  function moveLens(d,x,width){
    d.bar.style.setProperty('--slide-x',x+'px');
    d.bar.style.setProperty('--slide-w',width+'px');
    if(d.refract?.move(x,width)&&d.active&&!frame)frame=requestAnimationFrame(draw)
  }
  function finish(cancel){
    cancelAnimationFrame(frame);frame=0;
    const d=drag;drag=null;
    if(!d)return;
    clearTimeout(d.hold);
    if(d.action){
      if(d.active)d.action.finish(d.x-d.startX,cancel||interrupted(d),performance.now()-d.time<220);
      return
    }
    if(!d.bar.classList.contains('sliding'))return;
    const {bar,from,index}=d;
    if(d.active&&d.effort&&bar.isConnected)bar.slideFrom=bar.querySelector('.lens').getBoundingClientRect().left;
    bar.classList.toggle('landing',!!d.refract&&!cancel);
    d.refract?.clear();
    bar.classList.remove('sliding');
    bar.style.removeProperty('--slide-x');bar.style.removeProperty('--slide-w');
    if(!d.active||!bar.isConnected||!S.session)return;
    if(d.segment){
      if(!cancel&&index!==from)d.buttons[index].click();
      return
    }
    if(d.effort){
      if(cancel||index===from||!connected())refreshPicker();
      else chooseOption('thought_level',d.buttons[index].dataset.value)
    }
  }
  function draw(){
    frame=0;
    const d=drag;
    if(!d)return;
    if(d.action){d.action.move(d.x-d.startX,d.startY);return}
    const {bar,items,buttons,from,x,direct,effort}=d;
    if(!bar.isConnected||!S.session||!bar.clientWidth){finish(true);return}
    const last=buttons.length-1;
    let position;
    if(direct){
      const local=x-bar.getBoundingClientRect().left-bar.clientLeft;
      // 档位名称可能很长，停在两侧时继续滚动，露出屏外的选项。
      if(effort&&bar.scrollWidth>bar.clientWidth){
        const edge=24,delta=local-clamp(local,edge,bar.clientWidth-edge);
        const before=bar.scrollLeft;
        bar.scrollLeft+=clamp(delta/edge,-1,1)*9;
        if(before!==bar.scrollLeft)frame=requestAnimationFrame(draw)
      }
      const at=local+bar.scrollLeft-items.offsetLeft;
      let i=0;
      while(i<last&&at>=buttons[i+1].offsetLeft)i++;
      const b=buttons[i];
      if(!b.offsetWidth){finish(true);return}
      position=i+(at-b.offsetLeft)/b.offsetWidth-.5
    }else{
      // 空白处按手指移动距离翻页，避免窄屏同样一滑多跳一页。
      position=Math.max(0,from)+(d.startX-x)/(effort?60:110)
    }
    position=clamp(position,0,last);
    const index=Math.round(position);
    const left=buttons[Math.floor(position)],right=buttons[Math.ceil(position)];
    const mix=(a,b)=>a+(b-a)*(position%1);
    const offset=mix(left.offsetLeft,right.offsetLeft),width=mix(left.offsetWidth,right.offsetWidth);
    if(!direct&&effort)bar.scrollLeft=Math.max(offset+width-bar.clientWidth+items.offsetLeft*2,Math.min(bar.scrollLeft,offset));
    moveLens(d,offset,width);
    if(d.index===index)return;
    const direction=Math.sign(index-d.index);
    d.index=index;
    if(effort){bar.previewLevel(index);return}
    if(d.segment)return;
    if(bar.id==='nav')goTab(buttons[index].dataset.key);
    else goPage(buttons[index].dataset.route);
    // 只移动正文，保持手指下的导航栏和顶部标题稳定。
    if(prefs.motion&&!matchMedia('(prefers-reduced-motion: reduce)').matches){
      const content=$({home:'#list',work:'#workspace',usage:'.usage-body',preferences:'.pref-body'}[S.route]);
      content?.animate?.([{transform:'translateX('+direction*14+'px)',opacity:.8},{transform:'none',opacity:1}],
        {duration:140,easing:'ease-out'})
    }
  }
  app.addEventListener('pointerdown',e=>{
    if(!e.isPrimary){finish(true);return}
    if(e.button!==0||!S.session)return;
    finish(true);blockClick=false;
    closeThreadActions(e.target.closest('.thread-row'));
    const bar=gestureTarget(e);
    if(!bar)return;
    const start={id:e.pointerId,startX:e.clientX,startY:e.clientY,time:performance.now(),dialog:e.target.closest('dialog[open]')};
    if(!(bar instanceof Element)){drag={...start,action:bar,direct:bar.direct};return}
    const buttons=[...bar.querySelectorAll('button')];
    if(buttons.length<2||buttons.some(b=>b.disabled))return;
    const from=buttons.findIndex(b=>b.matches('[aria-current=page],[aria-pressed=true],[aria-checked=true]'));
    const items=bar.querySelector('.slide-options');
    if(!items)return;
    const d=drag={...start,bar,items,buttons,from,index:from,effort:bar.classList.contains('efforts'),
      direct:bar.contains(e.target),segment:bar.matches('#usage .segments')};
    // 轻点仍由原按钮处理。按住时先浮起，不提前切页或提交档位。
    if(d.direct&&prefs.motion&&!prefs.solid)d.hold=setTimeout(()=>{
      const b=e.target.closest('button')||buttons[from];
      if(!b||!b.offsetWidth||!S.session)return;
      lift(d);moveLens(d,b.offsetLeft,b.offsetWidth)
    },80)
  });
  app.addEventListener('pointermove',e=>{
    const d=drag;
    if(!d||d.id!==e.pointerId)return;
    if(!d.active){
      const dx=Math.abs(e.clientX-d.startX),dy=Math.abs(e.clientY-d.startY);
      if(Math.max(dx,dy)<(d.direct?5:12))return;
      if(dx<dy*(d.direct?1.2:1.55)||d.action&&interrupted(d)){finish(true);return}
      d.active=blockClick=true;
      // 捕获到稳定的父节点，切换页面后原来的空白区可能已被替换。
      d.owner=d.dialog||app;
      d.owner.setPointerCapture(e.pointerId);
      clearTimeout(d.hold);
      if(d.bar&&!d.bar.classList.contains('sliding'))lift(d)
    }
    d.x=e.clientX;
    if(!frame)frame=requestAnimationFrame(draw)
  });
  app.addEventListener('pointerup',e=>{
    if(!drag||drag.id!==e.pointerId)return;
    if(drag.active){
      cancelAnimationFrame(frame);drag.x=e.clientX;draw()
    }
    finish(false)
  });
  app.addEventListener('pointercancel',e=>{if(drag?.id===e.pointerId)finish(true)});
  app.addEventListener('lostpointercapture',e=>{if(drag?.id===e.pointerId&&drag.owner===e.target)finish(true)});
  window.addEventListener('blur',()=>finish(true));
  $('#list').addEventListener('scroll',()=>closeThreadActions(),{passive:true});
  app.addEventListener('click',e=>{
    if(!blockClick||!e.detail)return;
    blockClick=false;e.preventDefault();e.stopImmediatePropagation()
  },true)
}
