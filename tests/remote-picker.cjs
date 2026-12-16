// 用实际底部弹层选择模型，所有设置都由真实主机确认。
const assert=require('node:assert/strict');

async function chooseAgent(page,id){
  await page.locator('#draft').focus();
  await page.locator('#model:enabled').click();
  const panel=page.locator('#option-panel');
  await panel.locator('[data-agent="'+id+'"]').click();
  await panel.locator('.model-option').first().click();
  await panel.getByRole('button',{name:'完成'}).click();
  await panel.waitFor({state:'hidden'})
}
async function controls(page,shot){
  const panel=page.locator('#option-panel');
  if(!await panel.isVisible()){
    await page.locator('#draft').focus();
    await page.locator('#model:enabled').click()
  }
  await panel.getByRole('radio',{name:'中',exact:true}).click();
  await panel.getByRole('radio',{name:'中',checked:true}).waitFor();
  const speed=panel.getByRole('switch',{name:'快速模式'});
  if(await speed.getAttribute('aria-checked')==='false')await speed.click();
  await panel.getByRole('switch',{checked:true}).waitFor();
  await panel.getByRole('button',{name:'完成'}).click();
  await page.locator('#model').filter({hasText:'中'}).waitFor();
  await page.locator('#config .speed').waitFor();
  await page.locator('#config .permission-chip:enabled').click();
  if(shot)await shot(page,'permission-menu');
  await panel.getByRole('button',{name:'Auto',exact:true}).click();
  await page.locator('#config').getByRole('button',{name:'权限模式 · Auto',exact:true}).waitFor()
}
// 让弧边扫过相邻图标，确认有真实像素，同时按住本身不换页。
async function checkLens(p,shot){
  const box=await p.locator('#work-tab').boundingBox();
  const x=box.x+box.width/2,y=box.y+box.height/2;
  await p.mouse.move(x,y);await p.mouse.down();
  try{
    await p.locator('#tabs .rim').first().waitFor();
    assert(await p.locator('#home').isVisible());
    const icon=await p.locator('#usage-tab svg').boundingBox();
    const edge=await p.locator('#tabs .rim').last().boundingBox();
    const shift=icon.x+icon.width/2-edge.x-edge.width;
    await p.mouse.move(x+shift,y,{steps:4});
    await p.locator('#work').waitFor();
    await p.waitForFunction(()=>{
      const c=document.querySelector('#tabs .rim:last-child');
      return c?.getContext('2d').getImageData(0,0,c.width,c.height).data.some((n,i)=>i%4===3&&n>120)
    });
    await shot(p,'drag-glass')
  }finally{await p.mouse.up()}
  assert.equal(await p.locator('.rim').count(),0);
  await p.locator('#sessions').click();
  await p.locator('#home').waitFor()
}
// 同一次拖动中每经过一项都应立即切换，松手不能再点回起点。
async function slide(p,start,steps){
  const box=await start.boundingBox(),x=box.x+box.width/2,y=box.y+box.height/2;
  await p.mouse.move(x,y);await p.mouse.down();
  try{
    for(const [target,selected] of steps){
      const b=typeof target==='number'?null:await target.boundingBox();
      await p.mouse.move(b?b.x+b.width/2:x+target,y,{steps:5});
      await selected.waitFor();
      await p.locator('.sliding .rim').first().waitFor()
    }
  }finally{await p.mouse.up()}
  await steps.at(-1)[1].waitFor();
  assert.equal(await p.locator('.sliding,.rim').count(),0)
}
async function checkPicker({p,q,shot,switchAgent}){
  await checkLens(p,shot);
  await slide(p,p.locator('#sessions'),[
    [p.locator('#settings'),p.locator('#preferences')],
    [p.locator('#work-tab'),p.locator('#work')]
  ]);
  const tab=name=>p.locator('#nav').getByRole('button',{name,pressed:true});
  await slide(p,tab('改动'),[
    [p.locator('#nav').getByText('终端'),tab('终端')],
    [p.locator('#nav').getByText('文件'),tab('文件')]
  ]);
  await p.locator('#workspace .files-list').waitFor();
  await slide(p,p.locator('#workspace .scroll'),[[88,tab('改动')]]);
  await p.locator('#sessions').click();
  await p.locator('#home').waitFor();
  console.log('通过　主导航和工作区来回拖动、空白区域切页');
  await p.locator('#new').click();
  await p.locator('#draft').fill('quick 验证模型栏');
  await shot(p,'new-blank');
  assert(!await p.locator('#sheet').isVisible());
  assert.equal(await p.locator('#new-project:visible').count(),1);
  await p.locator('#back').click();await p.locator('#new').click();
  assert.equal(await p.locator('#draft').inputValue(),'quick 验证模型栏');
  await chooseAgent(p,'mock');
  await p.locator('#send').click();
  await p.locator('#messages .assistant .tools').last().waitFor();
  await p.locator('#draft').focus();
  await p.locator('#model').filter({hasText:'Mock Small'}).waitFor();
  const panel=p.locator('#option-panel');
  await p.locator('#model:enabled').click();
  await panel.getByRole('radio',{name:'低',exact:true}).waitFor();
  await p.waitForFunction(()=>document.querySelector('#option-panel svg[data-name=star]')?.getBBox().width>0);
  await shot(p,'models');
  // 桌面只切换一个账号，两个已打开的手机页面都应收到变化。
  await q.locator('#usage-tab').click();
  await q.locator('#usage').getByText('额度',{exact:true}).click();
  const quota=q.locator('.quota[data-profile="mock-claude"]');
  const provider=panel.locator('[data-agent="mock-claude"]');
  await quota.waitFor();await provider.waitFor();
  switchAgent('mock-claude',false);
  await quota.waitFor({state:'detached'});await provider.waitFor({state:'detached'});
  assert(await panel.locator('[data-agent="mock"]').isVisible());
  assert(await q.locator('.quota[data-profile="mock-codex"]').isVisible());
  switchAgent('mock-claude',true);
  await quota.waitFor();await provider.waitFor();
  console.log('通过　桌面开关同步刷新手机已打开的模型面板和额度页');
  // 同一设备的另一页改档，本页保留搜索词并就地更新，不能要求关掉重选。
  const other=await p.context().newPage();
  try{
    other.setDefaultTimeout(9000);
    await other.goto(new URL(p.url()).origin);
    await other.locator('#list .entry').first().click();
    await other.locator('#draft').focus();
    await other.locator('#model:enabled').click();
    await panel.getByRole('searchbox').fill('mock');
    await other.getByRole('radio',{name:'中',exact:true}).click();
    await panel.getByRole('radio',{name:'中',checked:true}).waitFor();
    assert.equal(await panel.getByRole('searchbox').inputValue(),'mock');
    await other.getByRole('radio',{name:'低',exact:true}).click();
    await panel.getByRole('radio',{name:'低',checked:true}).waitFor();
    console.log('通过　另一端修改思考档位，弹层原地更新且保留搜索内容')
  }finally{await other.close()}
  const level=name=>panel.getByRole('radio',{name,exact:true});
  const checked=name=>panel.getByRole('radio',{name,checked:true});
  await slide(p,level('低'),[[level('中'),checked('中')],[level('低'),checked('低')]]);
  await slide(p,panel.locator('.effort-header'),[[-65,checked('中')]]);
  await panel.locator('.effort-option[aria-checked=true]:enabled').waitFor();
  await checked('中').waitFor();
  console.log('通过　思考程度拖动预览、滑回原档、空白处换档并等主机确认');
  await panel.getByRole('searchbox').fill('mock-large');
  await panel.getByRole('button',{name:'添加到收藏 Mock Large'}).click();
  assert(await panel.getByRole('option',{name:'Mock Large'}).getAttribute('aria-selected')==='false');
  await panel.getByRole('tab',{name:'收藏'}).click();
  await panel.getByRole('option',{name:'Mock Large',exact:true}).click();
  await panel.getByRole('option',{name:'Mock Large',selected:true}).waitFor();
  await shot(p,'effort-menu');
  await controls(p,shot);
  await shot(p,'model-controls');
  await p.locator('#config .speed:enabled').click();
  await panel.getByRole('switch',{name:'快速模式'}).click();
  await panel.getByRole('switch',{checked:false}).waitFor();
  await panel.getByRole('button',{name:'完成'}).click();
  await p.locator('#back').click();await p.locator('#new').click();
  await p.locator('#draft').fill('quick 新会话的模型和权限');
  await p.locator('#config .permission-chip:enabled').click();
  await panel.getByRole('button',{name:'Auto',exact:true}).click();
  await p.locator('#model').click();
  await panel.getByRole('option',{name:'Mock Small',exact:true}).click();
  await panel.getByRole('radio',{name:'低',exact:true}).click();
  await panel.getByRole('switch',{name:'快速模式'}).click();
  await panel.getByRole('switch',{checked:true}).waitFor();
  await panel.getByRole('button',{name:'完成'}).click();
  assert.equal(await p.locator('#draft').inputValue(),'quick 新会话的模型和权限');
  const auto=p.locator('#config').getByRole('button',{name:'权限模式 · Auto',exact:true});
  await auto.waitFor();
  await shot(p,'new-permission');
  await p.locator('#send').click();
  await p.locator('#messages .assistant .tools').last().waitFor();
  await p.locator('#draft').focus();
  await p.locator('#model').filter({hasText:'Mock Small'}).filter({hasText:'低'}).waitFor();
  await p.locator('#config .speed').waitFor();
  await auto.click();
  await panel.getByRole('button',{name:'询问',exact:true}).click();
  await p.locator('#config').getByRole('button',{name:'权限模式 · 询问',exact:true}).waitFor();
  await p.setViewportSize({width:320,height:670});
  assert(await p.locator('.actions').evaluate(n=>n.scrollWidth<=n.clientWidth+1));
  await chooseAgent(p,'mock-claude');
  await p.locator('#model[aria-label*="测试 claude"]').waitFor();
  console.log('通过　空白首问、草稿、收藏搜索、思考程度、权限、速度、新会话首轮、窄屏及切换模型')
}
module.exports={chooseAgent,controls,checkPicker};
