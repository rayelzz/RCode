'use strict';
// 背景图仅在本设备上存储，按主机和设备隔离，不经过会话附件或网关上传。
const backgrounds=(()=>{
  const modes=['light','dark'];
  let owner='',urls={},version=0;

  function store(key,op,value){
    return new Promise((resolve,reject)=>{
      const request=indexedDB.open('rcode-wallpapers',1);
      request.onupgradeneeded=()=>request.result.createObjectStore('images');
      request.onerror=()=>reject(request.error);
      request.onsuccess=()=>{
        const db=request.result;
        const tx=db.transaction('images',op==='get'?'readonly':'readwrite');
        const table=tx.objectStore('images');
        const work=op==='put'?table.put(value,key):op==='delete'?table.delete(key):table.get(key);
        tx.oncomplete=()=>resolve(work.result);
        tx.onabort=()=>reject(tx.error);
        db.close()
      }
    })
  }
  function release(){
    version++;
    for(const url of Object.values(urls))URL.revokeObjectURL(url);
    urls={};owner='';
    const root=document.documentElement;
    delete root.dataset.wallpaper;
    root.style.removeProperty('--wall-veil');
    root.style.removeProperty('--wall-image')
  }
  const source=mode=>urls[mode]||'/wallpaper-'+mode+'.svg';
  function transparency(value){
    const root=document.documentElement;
    root.dataset.wallpaper=value===100?'off':'on';
    root.style.setProperty('--wall-veil',value+'%')
  }
  function apply(){
    const root=document.documentElement;
    if(!owner)return;
    transparency(prefs.wallpaper);
    root.style.setProperty('--wall-image','url("'+source(root.dataset.theme)+'")')
  }
  function load(){
    release();
    owner=prefKey();
    const batch=version;
    for(const mode of modes){
      store(owner+'.'+mode,'get').then(record=>{
        if(batch!==version||!(record?.bytes instanceof ArrayBuffer))return;
        urls[mode]=URL.createObjectURL(new Blob([record.bytes],{type:record.type}));
        apply();
        if(S.route==='preferences')refreshPreferences()
      }).catch(()=>{}) // 禁用存储时仍能使用内置图
    }
  }
  async function change(mode,file){
    const batch=version;
    if(file){
      if(file.size>32*1024*1024)return notify('请选择 32 MB 以内的图片');
      const test=new Image(),tmp=URL.createObjectURL(file);
      try{
        test.src=tmp;
        await test.decode();
        if(!test.naturalWidth||!test.naturalHeight)throw Error()
      }catch{return notify('无法打开这张图片，请换一张')}
      finally{URL.revokeObjectURL(tmp)}
    }
    if(batch!==version)return;
    // WebKit 写入 File 时可能丢失临时文件访问权，持久化图片字节。
    const key=owner+'.'+mode;
    try{
      if(file)await store(key,'put',{bytes:await file.arrayBuffer(),type:file.type});
      else await store(key,'delete')
    }catch{return notify('无法保存背景，请检查浏览器的存储空间')}
    if(batch!==version)return;
    if(urls[mode])URL.revokeObjectURL(urls[mode]);
    delete urls[mode];
    if(file)urls[mode]=URL.createObjectURL(file);
    if(file&&prefs.wallpaper===100)savePreference('wallpaper',wallPresets.normal);
    apply();refreshPreferences()
  }
  function settings(){
    const box=el('div','wall-options');
    const control=el('div','wall-level');
    control.setAttribute('role','group');control.setAttribute('aria-label','背景强度');
    const slider=Object.assign(el('input'),{type:'range',min:0,max:100,step:1,value:prefs.wallpaper});
    slider.setAttribute('aria-label','背景透明度');
    const percent=el('span','wall-percent');
    const row=el('label','wall-transparency','背景透明度',slider,percent);
    function preview(){
      const value=slider.valueAsNumber;
      percent.textContent=value+'%';
      slider.setAttribute('aria-valuetext',percent.textContent);
      for(const b of control.children)b.setAttribute('aria-pressed',String(b.value===slider.value));
      transparency(value)
    }
    slider.oninput=preview;
    slider.onchange=()=>savePreference('wallpaper',slider.valueAsNumber);
    for(const [key,label] of Object.entries({off:'关闭',soft:'柔和',normal:'标准',vivid:'鲜明'})){
      const b=button(label,()=>{slider.value=b.value;preview();savePreference('wallpaper',slider.valueAsNumber)});
      b.value=wallPresets[key];control.append(b)
    }
    preview();
    const choices=el('div','wall-choices');
    for(const mode of modes){
      const label=mode==='light'?'浅色':'深色';
      const input=Object.assign(el('input'),{type:'file',accept:'image/jpeg,image/png,image/webp,image/heic,image/heif',hidden:true});
      input.onchange=()=>{
        const file=input.files[0];
        input.value='';
        if(file)change(mode,file)
      };
      const image=Object.assign(el('img'),{src:source(mode),alt:''});
      const pick=button('',()=>input.click(),'wall-pick');
      pick.setAttribute('aria-label','更换'+label+'背景');
      const sample=el('span','wall-sample',image);
      const palette=mode==='light'?prefs.accent:prefs.accentDark;
      sample.style.backgroundColor=(ownThemes[palette]||palettes[palette]||palettes.blue)[mode==='light'?1:2];
      sample.style.color=mode==='light'?'#191919':'#f5f5f5';
      pick.append(sample,el('span','',label),el('span','wall-edit','更换图片'));
      const card=el('div','wall-card',input,pick);
      if(urls[mode])card.append(button('恢复默认',()=>change(mode,null),'wall-reset'));
      choices.append(card)
    }
    box.append(control,row,choices);
    return box
  }
  return {load,apply,release,settings}
})();

