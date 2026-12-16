'use strict';
// 一次横滑只归起点所在的控件或页面处理。手指移出控件也不改交给底层导航。
function threadRow(id){
  return $('#list .entry[data-thread="'+CSS.escape(id)+'"]')?.closest('.thread-row:has(.row-actions)')
}
function closeThreadActions(except){
  const row=$('#list .thread-row.revealed');
  if(!row||row===except)return false;
  row.classList.remove('revealed');return true
}
function rowDrag(row){
  const id=row.querySelector('.entry').dataset.thread;
  const open=row.classList.contains('revealed'),width=row.querySelector('.row-actions').offsetWidth;
  return {
    move(dx){
      if(!row?.isConnected)row=threadRow(id);
      if(!row)return;
      const offset=Math.min(width,Math.max(0,(open?width:0)-dx));
      row.classList.toggle('dragging',open||offset>0);
      if(open||offset>0)row.style.setProperty('--offset',-offset+'px')
    },
    finish(dx,cancel,quick){
      row=threadRow(id);
      if(!row)return;
      const threshold=quick?25:Math.min(74,width*.36);
      row.classList.toggle('revealed',cancel?open:open?dx<threshold:dx<=-threshold);
      row.classList.remove('dragging');
      row.style.removeProperty('--offset')
    }
  }
}

// 只在松手时返回、引用或切换相邻项，拉回起点和系统中断都不执行。
function swipeAction(node,run,{both=false,reply=null}={}){
  const route=S.route,thread=S.current,tab=S.tab,page=prefsPage;
  const motion=prefs.motion&&!matchMedia('(prefers-reduced-motion: reduce)').matches;
  let cue;
  return {
    move(dx,y){
      // 对话在主机推送时会重绘，始终按消息序号找回同一条回复。
      if(reply&&!node?.isConnected)node=reply();
      if(!motion||!node)return;
      const amount=both?dx:Math.max(0,dx);
      const offset=Math.sign(amount)*Math.min(76,Math.abs(amount)*.64);
      node.style.translate=offset+'px 0';
      if(reply){
        if(!cue){
          cue=el('div','swipe-reply',icon('reply'));
          $('#app').append(cue)
        }
        cue.style.top=y+'px';cue.style.opacity=Math.min(1,amount/60);
        cue.classList.toggle('ready',amount>=64)
      }
    },
    finish(dx,cancel,quick){
      cue?.remove();
      if(!node)return;
      const pos=node.style.translate;
      node.style.translate='';
      if(!node.isConnected||S.route!==route||S.current!==thread||S.tab!==tab||page!==prefsPage)return;
      const commit=!cancel&&(both?Math.abs(dx):dx)>=(quick&&!reply?36:64);
      if(pos&&(!commit||reply))node.animate([{translate:pos},{translate:'0px 0px'}],{duration:165,easing:'ease-out'});
      if(commit)run(Math.sign(dx))
    }
  }
}
function switchDrag(control){
  const on=control.checked;
  return {
    direct:true,
    move(dx){
      control.classList.add('dragging');
      control.style.setProperty('--knob',Math.min(17,Math.max(0,(on?17:0)+dx))+'px')
    },
    finish(dx,cancel){
      control.classList.remove('dragging');control.style.removeProperty('--knob');
      if(!cancel&&control.isConnected&&control.checked===on&&(on?-dx:dx)>=12)control.click()
    }
  }
}
function gestureTarget(e){
  const node=e.target,edge=e.clientX<=26;
  const bar=node.closest('#tabs,.segments,.efforts');
  if(bar)return bar;
  const photo=node.closest('.photo-pane:not(.zoomed)');
  if(photo?.movePhoto)return swipeAction(photo,dx=>photo.movePhoto(-dx),{both:true});
  if(node.matches('#preferences .pref-row .switch:enabled'))return switchDrag(node);
  if(node.closest('input,select,textarea,[contenteditable],a,summary,iframe,.grip,.chips,.shellbox,.xterm,.keys,.path-trail,.image-preview,.table-scroll,.chart-scroll,.heat,.provider-rail,.model-row,.rv-root,.code-block,.photo-pane,.composer-options'))return;
  if(node.closest('dialog')){
    if(node.closest('#option-panel.model')&&!node.closest('button,label,pre'))return pickerPanel.querySelector('.efforts');
    return
  }
  if(!node.closest('#main')||S.route==='pair')return;
  const home=node.closest('#home'),row=node.closest('.thread-row');
  const back=target=>swipeAction(target,goBack);
  if(home){
    const filtered=listMode!=='all'||!$('.find-row').hidden||$('#filter').value;
    if(row?.querySelector('.row-actions')&&!node.closest('.entry-more')){
      if(!row.classList.contains('revealed')&&edge&&filtered&&S.route==='home')return back(home);
      return rowDrag(row)
    }
    if(filtered)return S.route==='home'?back(home):null;
    if(row||S.route!=='home'||node.closest('button'))return
  }
  if(node.closest('#ask')){
    if(current()?.asks?.length>1&&!node.closest('pre,button'))return swipeAction($('#ask'),dx=>changeAsk(-dx),{both:true});
    return
  }
  if(S.route==='chat'){
    if(node.closest('#bottom,pre,.tools,button')||!getSelection()?.isCollapsed)return;
    if(edge||node.closest('#bar,#topic')){
      if(edge&&e.pointerType==='mouse'&&!node.closest('.message'))e.preventDefault();
      return back($('#stage'))
    }
    const article=node.closest('#messages .assistant:not(.past)');
    if(e.pointerType==='touch'&&article&&node.closest('.body')&&!S.sideDraft){
      const reply=()=>view.querySelector('.assistant[data-seq="'+article.dataset.seq+'"]');
      if(article.querySelector('.quote-reply:enabled'))
        return swipeAction(article,()=>reply()?.querySelector('.quote-reply:enabled')?.click(),{reply})
    }
    return
  }
  if(S.route==='preferences'){
    if(prefsPage||S.prefBack||$('#preferences input[type=search]')?.value)return back($('#preferences'))
  }
  if(S.route==='work'){
    const file=space.querySelector('.file-head');
    if(edge&&(file||workDetail()||S.workTurn||term||S.tab==='files'&&folderStack.length)&&!node.closest('pre'))return back($('#work'));
    if(file||activeDiff){
      const diff=$('#diff');
      // 长行始终原生横滚，到边界也不切文件。文件名仍能左右滑动切换。
      if(diff&&lastChanges?.files?.length>1&&(node.closest('.file-head')&&!node.closest('button')||
        node.closest('#diff.swipe-diff')&&!node.closest('.split-lines'))){
        return swipeAction(diff,dx=>diff.moveFile(-dx),{both:true})
      }
      if(!node.closest('pre,.file-markdown,button'))return back(space);
      return
    }
    if(term||S.tab==='files'&&(folderStack.length||folderSearch()?.value)||S.workTurn)return back(space);
    if(node.closest('button:not(.entry),pre'))return;
    if($('#nav button'))return $('#nav');
    return
  }
  if(S.route==='usage'){
    if(S.usageBack&&(edge||node.closest('.page-head')))return back($('#usage'));
    if(!node.closest('button,pre'))return $('#usage>.segments');
    return
  }
  if(!edge&&!$('#dock').hidden&&!node.closest('button,label,pre'))return $('#tabs')
}
