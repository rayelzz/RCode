'use strict';
// 按下时取一次本栏的图标路径和字形。只在左右两道弧边重采样，中间和外侧用原按钮。
function slideInk(items,radius,regions){
  const source=el('canvas'),box=items.getBoundingClientRect();
  source.width=Math.ceil(box.width*2);source.height=Math.ceil(box.height*2);
  const ctx=source.getContext('2d');
  if(!ctx)return;
  ctx.scale(2,2);ctx.lineCap=ctx.lineJoin='round';
  ctx.textAlign='center';ctx.textBaseline='middle';
  for(const button of items.children){
    const svg=button.querySelector('svg');
    if(svg){
      const icon=svg.getBoundingClientRect();
      ctx.save();ctx.translate(icon.left-box.left,icon.top-box.top);
      ctx.scale(icon.width/24,icon.height/24);
      ctx.lineWidth=parseFloat(getComputedStyle(svg).strokeWidth);
      ctx.stroke(new Path2D(svg.querySelector('path').getAttribute('d')));
      ctx.restore();
      // 底部导航只让图标折射，文字、数字和提醒点一直保持清晰。
      regions.push({node:svg.parentElement,x:icon.left-box.left,y:box.height/2+box.top-icon.top,width:icon.width});
      continue
    }
    const rect=button.getBoundingClientRect(),style=getComputedStyle(button);
    const x=rect.left-box.left+rect.width/2;
    ctx.font=style.fontWeight+' '+style.fontSize+' '+style.fontFamily;
    ctx.fillText(button.textContent,x,rect.top-box.top+rect.height/2);
    if(button.classList.contains('default')){
      ctx.beginPath();ctx.arc(x,box.height-5,2,0,2*Math.PI);ctx.fill()
    }
  }
  if(!regions.length)regions.push({node:items,x:0,y:box.height/2,width:box.width});
  const pad=radius*2;
  return ctx.getImageData(-pad,0,source.width+pad*2,source.height)
}

// 预先算好每个弧边的采样位置。跨过宽度不同的档位时，只需移动两端。
function glassRim(ink,radius,depth,color,side){
  const canvas=el('canvas','rim');
  canvas.width=radius*2;canvas.height=radius*4;
  const ctx=canvas.getContext('2d');
  if(!ctx)return;
  const image=ctx.createImageData(canvas.width,canvas.height),data=image.data;
  const samples=[],r=canvas.width,strength=depth>7 ? .9 : .58;
  for(let y=0;y<canvas.height;y++){
    for(let x=0;x<r;x++){
      const dx=side===1?x+.5:x+.5-r,dy=y+.5-r;
      const dist=Math.sqrt(dx*dx+dy*dy),t=(r-dist)/(2*depth);
      if(t<=0||t>=1)continue;
      // 由内向外逐渐放大，在最外缘收回，留一条轻微的色散。
      const scale=1+2*depth*strength*t*(1-t**3)/dist;
      const row=Math.floor(ink.height/2+dy*scale);
      if(row<0||row>=ink.height)continue;
      const k=(y*r+x)*4;
      samples.push(k,row*ink.width+dx*scale-.5,Math.round(2*(1-t))*4);
      data[k+2]=color[2]
    }
  }
  return {canvas,paint(center){
    const origin=r+center*2,src=ink.data;
    for(let i=0;i<samples.length;i+=3){
      const k=samples[i],pos=origin+samples[i+1],p=Math.floor(pos)*4+3,s=samples[i+2];
      const a=src[p]+(src[p+4]-src[p])*(pos%1),b=src[p-s],c=src[p+s];
      data[k]=color[0]+Math.max(0,b-a)*.54;
      data[k+1]=color[1]+Math.max(0,c-a)*.55;
      data[k+3]=Math.max(a,b*.52,c*.52)
    }
    ctx.putImageData(image,0,0)
  }}
}
function slideGlass(bar,items){
  if(prefs.solid||!prefs.motion||!CSS.supports('clip-path','path(evenodd, "M0 0H1V1Z")')||
    matchMedia('(prefers-reduced-transparency: reduce), (prefers-reduced-motion: reduce)').matches)return;
  const dock=bar.id==='tabs',raise=dock?9:5,depth=dock?11:7;
  const radius=items.offsetHeight/2+raise;
  // 浏览器禁用画布读回时，保留原来的滑动选择。
  const regions=[];
  let ink;
  try{ink=slideInk(items,radius,regions)}catch{return}
  if(!ink)return;
  const hex=getComputedStyle(bar).getPropertyValue('--blue').trim();
  const color=[1,3,5].map(i=>parseInt(hex.slice(i,i+2),16));
  const left=glassRim(ink,radius,depth,color,-1),right=glassRim(ink,radius,depth,color,1);
  if(!left||!right)return;
  const lens=bar.querySelector('.lens');
  lens.setAttribute('aria-hidden','true');
  lens.replaceChildren(left.canvas,right.canvas);
  bar.style.setProperty('--lift',raise+'px');
  bar.style.setProperty('--radius',radius+'px');

  bar.classList.add('liquid');
  const max=items.offsetWidth;
  // 只挖掉被画布接替的两个半圆环。其余图标不参与裁剪。
  const inner=radius-depth;
  function arc(x,y,right){
    return 'M'+x+' '+(y-radius)+'a'+radius+' '+radius+' 0 0 '+right+' 0 '+2*radius+
      'v-'+depth+'a'+inner+' '+inner+' 0 0 '+(1-right)+' 0 -'+2*inner+'Z'
  }
  let previous,time,stretch=0;
  function move(x,width){
    const center=x+width/2,now=performance.now();
    // 快滑时拉长，停住后平滑收回。两端给新建按钮与滚动区留出间距。
    if(time){
      const dt=Math.max(1,now-time),speed=Math.min(1,Math.abs(center-previous)/Math.max(8,dt));
      stretch=Math.max(speed,stretch*Math.exp(-dt/55))
    }
    previous=center;time=now;
    const space=Math.min(x,max-x-width);
    const extra=Math.min(dock?16+stretch*5:9+stretch*3,Math.max(0,space+(dock?12:8)));
    const start=x-extra,end=x+width+extra;
    bar.style.setProperty('--flare',extra+'px');
    for(const {node,x,y,width} of regions){
      let cut='';
      if(start<x+width&&start+radius>x)cut+=arc(start+radius-x,y,0);
      if(end>x&&end-radius<x+width)cut+=arc(end-radius-x,y,1);
      node.style.clipPath=cut?'path(evenodd,"M-10 -10H'+(width+10)+'V'+(radius*2)+'H-10Z'+cut+'")':''
    }
    left.paint(start+radius);right.paint(end-radius);
    return stretch>.025
  }
  function clear(){
    lens.replaceChildren();
    bar.classList.remove('liquid');
    for(const name of ['--lift','--radius','--flare'])bar.style.removeProperty(name);
    for(const {node} of regions)node.style.clipPath=''
  }
  return {move,clear}
}
