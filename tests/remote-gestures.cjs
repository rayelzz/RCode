// Chromium 注入触摸序列，WebKit 拖动同一套指针手势。只使用隔离测试项目。
const assert=require('node:assert/strict');
module.exports=async({p,q,shot,visible,click,project})=>{
  const cdp=p.context().browser().browserType().name()==='chromium'?await p.context().newCDPSession(p):null;
  async function drag(x,y,dx,dy=0,cancel=false){
    const steps=9;
    if(!cdp){
      await p.mouse.move(x,y);await p.mouse.down();
      await p.mouse.move(x+dx,y+dy,{steps});await p.mouse.up()
    }else{
      const send=(type,x,y)=>cdp.send('Input.dispatchTouchEvent',{type,touchPoints:x==null?[]:[{x,y}]});
      await send('touchStart',x,y);
      for(let i=1;i<=steps;i++)await send('touchMove',x+dx*i/steps,y+dy*i/steps);
      await send(cancel?'touchCancel':'touchEnd')
    }
  }
  const route=()=>p.evaluate(()=>S.route);
  const at=async(locator,dx,dy=0)=>{
    await locator.waitFor();
    const [x,y]=await locator.evaluate(node=>{
      const r=node.getBoundingClientRect();return [r.x+r.width/2,r.y+r.height/2]
    });
    await drag(x,y,dx,dy)
  };
  await p.evaluate(()=>localStorage.setItem(prefKey(),JSON.stringify({swipe:false})));
  await p.reload();await visible(p,'#home');
  await p.locator('#settings').click();
  const settings=p.locator('#preferences');
  await settings.locator('[data-key=notifications]').click();
  if(cdp)await drag(92,420,123,0,true);
  await drag(230,416,-170);
  assert.deepEqual(await p.evaluate(()=>[S.route,prefsPage]),['preferences','notifications']);
  const toggle=settings.getByRole('switch').first();
  await at(toggle,-25);assert.equal(await toggle.isChecked(),false);
  await at(toggle,25);assert.equal(await toggle.isChecked(),true);
  await drag(110,416,89);
  await visible(p,'#preferences .pref-index');
  await settings.locator('[data-key=appearance]').click();
  await drag(130,370,14,-116);
  assert.deepEqual(await p.evaluate(()=>[S.route,prefsPage]),['preferences','appearance']);
  await drag(42,392,162);
  await visible(p,'#preferences .pref-index');
  await settings.getByRole('searchbox').fill('终端');
  await drag(106,545,115);
  await visible(p,'#preferences .pref-index');
  console.log('通过　设置详情与搜索仅返回一层，左滑和纵向滚动不切主导航');
  await p.locator('#usage-tab').click();
  const usage=p.locator('#usage');
  const tab=name=>usage.getByRole('button',{name,pressed:true,exact:true}).waitFor();
  await tab('统计');await visible(p,'.heat');
  await at(usage.locator('.range-row .segments'),34);
  await tab('月');
  await at(usage.locator('.tile').first(),-70);
  await tab('额度');
  await drag(70,228,140);await tab('统计');
  await visible(p,'.heat');
  await at(usage.locator('.heat'),-107);await tab('统计');
  assert.equal(await route(),'usage');
  console.log('通过　统计与额度、区间拖动和图表横滚互不串页');
  const fs=require('node:fs'),path=require('node:path');
  fs.mkdirSync(path.join(project,'子目录'));
  fs.writeFileSync(path.join(project,'子目录','记录.txt'),'单行'.repeat(400));
  await p.locator('#work-tab').click();
  await p.getByLabel('差异设置',{exact:true}).click();
  await visible(p,'#preferences .pref-body');
  await drag(90,531,150);
  await visible(p,'#work .change-files');
  const changed=p.locator('.change-files .entry');
  await changed.nth(1).waitFor();
  await changed.first().click();await visible(p,'#diff');
  const header=p.locator('.file-head .grow'),first=await header.innerText();
  await at(header,-93);
  await p.waitForFunction(name=>document.querySelector('.file-head .grow')?.innerText!==name,first);
  await at(header,94);
  await header.filter({hasText:first}).waitFor();
  await drag(6,293,132);await changed.first().waitFor();
  console.log('通过　差异文件名双向滑动和边缘返回');
  await p.locator('#nav [data-key=files]').click();
  const file=name=>p.locator('#workspace .entry').filter({hasText:name});
  await file('子目录').click();
  await file('记录.txt').waitFor();
  const filter=p.locator('#workspace input[type=search]');
  await filter.fill('记录');await file('记录.txt').click();
  await visible(p,'#workspace pre');
  await at(p.locator('#workspace pre'),-126);
  assert.equal(await route(),'work');await visible(p,'#workspace .file-head');
  if(cdp)assert.ok(await p.locator('#workspace pre').evaluate(n=>n.scrollLeft>0));
  await drag(7,344,136);await file('记录.txt').waitFor();
  assert.equal(await filter.inputValue(),'记录');
  await drag(81,483,132);assert.equal(await filter.inputValue(),'');
  await drag(205,483,-110);await file('记录.txt').waitFor();
  await drag(81,483,133);await file('子目录').waitFor();
  console.log('通过　差异设置返回、文件横滚、文件预览和嵌套目录逐级返回');
  const {chooseAgent}=require('./remote-picker.cjs');
  for(const name of ['检查订单状态','补充交互细节']){
    await p.locator('#new').click();await chooseAgent(p,'mock');
    await p.locator('#draft').fill(name+' quick');
    await p.locator('#send').click();
    await visible(p,'#messages .assistant .tools');
    if(cdp){
      await p.locator('#draft').fill('保留草稿');
      await at(p.locator('#messages .assistant .body').last(),98);
      await visible(p,'#quoted .ref');
      assert.equal(await p.locator('#draft').inputValue(),'保留草稿');
      await click(p,'移除引用');await p.locator('#draft').fill('')
    }
    await drag(9,409,161);await visible(p,'#home')
  }
  await visible(q,'#list .thread-row');
  assert.equal(await q.locator('.row-actions').count(),0);
  const items=p.locator('#list .thread-row'),opened=p.locator('.thread-row.revealed');
  if(cdp){
    const row=await items.first().boundingBox();
    await drag(204,row.y+row.height/2,-137,0,true);
    assert.equal(await opened.count(),0)
  }
  await at(items.first(),-145);await opened.waitFor();
  await at(items.nth(1),-141);
  assert.equal(await opened.count(),1);
  assert.equal(await items.nth(1).locator('.row-actions button').count(),3);
  await opened.locator('.row-actions button').first().evaluate(async b=>{await Promise.all(b.getAnimations().map(a=>a.finished))});
  assert.equal(await opened.evaluate(row=>row.scrollWidth),await opened.evaluate(row=>row.clientWidth));
  await shot(p,'thread-actions');
  await at(items.nth(1),128);assert.equal(await opened.count(),0);
  await at(items.first(),-144);await opened.getByRole('button',{name:'置顶'}).click();
  await p.locator('.group-toggle').filter({hasText:'置顶'}).waitFor();
  await at(items.first(),-147);await opened.getByRole('button',{name:'稍后'}).click();
  await visible(p,'#sheet[open]');
  await at(p.locator('#sheet .grip'),0,-75);
  await visible(p,'#sheet.full-sheet');
  await at(p.locator('#sheet .grip'),0,91);
  await visible(p,'#sheet:not(.full-sheet)[open]');
  await at(p.locator('#sheet .grip'),0,85);
  await p.locator('#sheet').waitFor({state:'hidden'});
  await at(items.first(),-151);await opened.getByRole('button',{name:'归档'}).click();
  await p.locator('#toast button').click();
  await items.nth(1).waitFor();
  assert.equal(await opened.count(),0);
  assert.equal(await route(),'home');
  console.log('通过　对话边缘返回、侧滑单行、置顶、稍后弹层拖动、归档撤销及只读权限');
  await p.reload();await visible(p,'#home');
  await p.locator('#list .entry[data-thread]').first().click();
  await visible(p,'#messages .assistant .tools');
  await p.locator('#draft').fill('返回后保留这条草稿');
  const thread=await p.evaluate(()=>{
    // 标记原会话所在的历史记录，单看返回后的页面会漏掉浏览器先退到列表的情况。
    history.replaceState({...history.state,originChat:true},'',location.href);
    window.backTrace=[];
    window.addEventListener('popstate',e=>backTrace.push(e.state?.originChat===true),true);
    return S.current
  });
  const fromChat=async(name,selector)=>{
    await p.locator('#more').click();
    await p.locator('#sheet').getByRole('button',{name,exact:true}).click();
    await visible(p,selector)
  };
  const checkChat=async()=>{
    await visible(p,'#chat');
    assert.equal(await p.evaluate(()=>S.current),thread);
    assert.equal(await p.locator('#draft').inputValue(),'返回后保留这条草稿');
    assert.equal(await p.locator('#home').isVisible(),false)
  };
  for(const [name,selector] of [['文件','.files-list'],['查看改动','.change-files'],['终端','#workspace .stack'],['设置','#preferences .pref-index']]){
    await fromChat(name,selector);
    await p.goBack();await checkChat();
    assert.equal(await p.evaluate(()=>backTrace.at(-1)),true,name+' 的浏览器上一页应是原会话')
  }
  await fromChat('文件','.files-list');
  await file('子目录').click();await file('记录.txt').waitFor();
  await p.goBack();await file('子目录').waitFor();
  assert.equal(await route(),'work');
  await p.locator('#nav [data-key=changes]').click();await changed.first().waitFor();
  await drag(7,408,145);await checkChat();
  await p.waitForFunction(()=>history.state?.originChat);
  await p.locator('#chat-changes').click();await changed.first().waitFor();
  await p.getByLabel('差异设置',{exact:true}).click();
  await p.getByLabel('返回工作区',{exact:true}).click();await changed.first().waitFor();
  await p.locator('#work-back').click();await checkChat();
  await p.waitForFunction(()=>history.state?.originChat);
  await p.goBack();await visible(p,'#home');
  console.log('通过　从会话进入文件、改动、终端和设置，浏览器返回、右滑和按钮均只退一层并保留草稿');
};
