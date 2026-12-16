// 同一主机连接可操作和只读设备，检查同步范围、浏览器偏好升级和入口迁移。
const assert=require('node:assert/strict');

module.exports=async({p,q,shot,visible})=>{
  const page=async(tab,id)=>{
    await tab.locator('#settings').click();
    const root=tab.locator('#preferences');
    if(id)await root.locator('[data-key="'+id+'"]').click();
    return root
  };
  const ready=async tab=>tab.waitForFunction(()=>sharedHost&&Object.keys(sharedHost.languages).length>1);
  const synced=async(k,v)=>{
    for(const tab of [p,q])await tab.waitForFunction(([k,v])=>prefs[k]===v,[k,v])
  };
  await ready(p);await ready(q);
  const root=await page(p);
  const pages=['appearance','notifications','chat','list','translation','voice','providers','dev','diff','terminal','environment','about'];
  assert.deepEqual(await root.locator('[data-key]').evaluateAll(ns=>ns.map(n=>n.dataset.key)),pages);
  await shot(p,'settings-index');
  // 只读设备也能设置本机图片，重载后保留。另一台设备仍用自己的背景。
  const light=await page(q,'appearance');
  const wall=tab=>tab.evaluate(()=>getComputedStyle(document.querySelector('#app')).backgroundImage);
  assert.match(await wall(q),/wallpaper-light\.svg/);
  const slider=light.getByRole('slider',{name:'背景透明度'});
  assert.equal(await slider.inputValue(),'57');
  await light.getByRole('button',{name:'柔和',exact:true}).tap();
  assert.equal(await slider.inputValue(),'78');
  await slider.fill('100');
  assert.doesNotMatch(await wall(q),/wallpaper-light/);
  await slider.fill('0');
  assert.match(await wall(q),/wallpaper-light/);
  await slider.fill('84');
  assert.equal(await light.locator('.wall-percent').textContent(),'84%');
  assert.equal(await light.locator('.wall-level [aria-pressed=true]').count(),0);
  await shot(q,'wall-transparency');
  await light.locator('.wall-card input').first().setInputFiles(require.resolve('../remote/web/icon.png'));
  await q.waitForFunction(()=>document.documentElement.style.getPropertyValue('--wall-image').includes('blob:'));
  await q.reload();await visible(q,'#home');await ready(q);
  await q.waitForFunction(()=>document.documentElement.style.getPropertyValue('--wall-image').includes('blob:'));
  assert.match(await wall(p),/wallpaper-dark\.svg/);
  await page(q,'appearance');
  assert.equal(await slider.inputValue(),'84');
  assert.equal(await p.evaluate(()=>prefs.wallpaper),57);
  // 老版本用档位名保存，升级时应保留相同的背景浓度。
  await q.evaluate(()=>localStorage.setItem(prefKey(),JSON.stringify({...prefs,wallpaper:'vivid'})));
  await q.reload();await visible(q,'#home');await ready(q);
  await page(q,'appearance');
  assert.equal(await slider.inputValue(),'28');
  await light.getByRole('button',{name:'标准',exact:true}).tap();
  assert.equal(await slider.inputValue(),'57');
  await light.locator('.wall-reset').tap();
  await q.waitForFunction(()=>document.documentElement.style.getPropertyValue('--wall-image').includes('wallpaper-light.svg'));
  await light.getByLabel('返回设置',{exact:true}).click();
  await shot(q,'settings-index-light');
  await root.getByLabel('搜索设置').fill('会话分组');
  assert.ok(await root.getByLabel('会话分组',{exact:true}).isVisible());
  for(const term of ['快捷键','滑动返回','添加到主屏幕','恢复默认']){
    await root.getByLabel('搜索设置').fill(term);
    assert.ok(await root.getByText('没有匹配的设置').isVisible(),term)
  }
  await root.getByLabel('搜索设置').fill('排版');
  const sizes=['界面字号','消息字号','代码字号','终端字号'];
  const setSizes=async values=>{
    for(const [i,value] of values.entries())await root.getByLabel(sizes[i],{exact:true}).selectOption(String(value))
  };
  const checkCaption=async expected=>{
    const search=root.getByLabel('搜索设置');
    await search.fill('会话分组');
    const caption=root.locator('.pref-name p').first();
    await p.evaluate(()=>notify('设置已保存'));
    for(const item of [caption,p.locator('#toast')])
      assert.equal(await item.evaluate(n=>getComputedStyle(n).fontSize),expected);
    await search.fill('排版')
  };
  await setSizes([17,20,18,16]);
  await shot(p,'settings-typography');
  const measured=()=>p.evaluate(()=>{
    const row=message({kind:'assistant',text:'正文\n\n```js\nconst x = 1\n```'});
    document.querySelector('#messages').append(row);
    const size=n=>getComputedStyle(n).fontSize;
    const result=[size(document.querySelector('.pref-name')),size(row.querySelector('.prose')),size(row.querySelector('pre code')),prefs.termFont];
    row.remove();return result
  });
  assert.deepEqual(await measured(),['17px','20px','18px','16']);
  await checkCaption('15px');
  await setSizes([11]);
  assert.deepEqual(await measured(),['11px','20px','18px','16']);
  await checkCaption('9px');
  // 旧版只有一个主题，升级后两侧都应沿用它。
  await p.evaluate(()=>{
    const saved=JSON.parse(localStorage.getItem(prefKey()));
    saved.accent='indigo';delete saved.accentDark;
    localStorage.setItem(prefKey(),JSON.stringify(saved))
  });
  await p.reload();await visible(p,'#home');await ready(p);
  await page(p,'appearance');
  const themes=root.locator('.theme-item'),cards=root.locator('.theme-card');
  const checkGrid=async()=>{
    const cells=await cards.evaluateAll(nodes=>nodes.map(n=>{
      const {x,y,width}=n.getBoundingClientRect(),title=n.querySelector('.theme-item span');
      return {x,y,width,fits:title.scrollWidth<=title.clientWidth+1}
    }));
    assert.equal(cells.length,7);
    for(const [i,c] of cells.entries()){
      assert.ok(c.fits&&c.width>0);
      assert.equal(c.x,cells[i%2].x);
      if(i%2)assert.ok(c.y===cells[i-1].y&&c.x>=cells[i-1].x+cells[i-1].width);
      else if(i)assert.ok(c.y>cells[i-2].y)
    }
  };
  const theme=name=>root.getByRole('button',{name,exact:true});
  const selected=async(light,dark)=>{
    for(const label of ['浅色 · '+light,'深色 · '+dark])
      assert.equal(await theme(label).getAttribute('aria-pressed'),'true',label);
    assert.equal(await root.locator('.theme-orb button[aria-pressed=true]').count(),2)
  };
  const tapOrb=async(i,x,y)=>{
    const r=await cards.nth(i).locator('.theme-orb').boundingBox();
    await p.touchscreen.tap(r.x+x,r.y+y)
  };
  assert.deepEqual(await themes.allTextContents(),['默认','桃霞','松青','晴海','琥珀','紫藤','星夜']);
  await checkGrid();await selected('星夜','星夜');
  await setSizes([14]);
  await theme('晴海').tap();await selected('晴海','晴海');
  await shot(p,'themes-paired');
  await tapOrb(1,13,27);await selected('桃霞','晴海');
  await tapOrb(2,27,13);await selected('桃霞','松青');
  assert.equal(await p.locator('html').getAttribute('data-accent'),'green');
  await shot(p,'themes-mixed');
  // 同样点到图标外的弧形区域，不能整套切换。
  await tapOrb(0,10,10);await selected('默认','松青');
  await tapOrb(3,30,30);await selected('默认','晴海');
  await tapOrb(1,13,27);await selected('桃霞','晴海');
  await root.getByLabel('返回设置',{exact:true}).click();
  await root.getByLabel('搜索设置').fill('紫藤');
  assert.deepEqual(await themes.allTextContents(),['紫藤']);
  await p.reload();await visible(p,'#home');await ready(p);
  await page(p,'appearance');
  await selected('桃霞','晴海');
  await p.emulateMedia({colorScheme:'light'});
  await p.waitForFunction(()=>document.documentElement.dataset.accent==='rose');
  await shot(p,'themes-light');
  await theme('深色').tap();
  assert.equal(await p.locator('html').getAttribute('data-accent'),'teal');
  await theme('浅色').tap();
  assert.equal(await p.locator('html').getAttribute('data-accent'),'rose');
  await p.emulateMedia({colorScheme:'dark'});await theme('跟随系统').tap();
  await theme('创建主题').click();
  await p.locator('#sheet').getByRole('button',{name:'保存并应用'}).click();
  await selected('自定义','自定义');
  await tapOrb(1,13,27);await selected('桃霞','自定义');
  await theme('移除主题 自定义').tap();await selected('桃霞','默认');
  await theme('默认').tap();await selected('默认','默认');
  await setSizes([11]);
  assert.deepEqual(await measured(),['11px','20px','18px','16']);
  assert.deepEqual(await q.evaluate(()=>[prefs.uiSize,prefs.font,prefs.codeSize,prefs.termFont]),['14','14','13','13']);
  await p.evaluate(()=>{
    localStorage.setItem(prefKey(),JSON.stringify({tools:false,alerts:'attention',confirmArchive:true,markdown:false,typeface:'serif',font:'15',codeSize:'12',termFont:'14'}));
  });
  await p.reload();await visible(p,'#home');await ready(p);
  assert.deepEqual(await p.evaluate(()=>[prefs.tools,prefs.notifyDone,prefs.notifyFailed,prefs.notifyWaiting,prefs.confirmArchive]),['failed',false,false,true,true]);
  assert.deepEqual(await p.evaluate(()=>[prefs.uiSize,prefs.font,prefs.codeSize,prefs.termFont]),['14','15','12','14']);
  await p.setViewportSize({width:320,height:670});
  await page(p);await shot(p,'settings-index-narrow');
  for(const path of pages){
    await root.locator('[data-key="'+path+'"]').click();
    if(path==='appearance'){
      await shot(p,'themes-narrow');
      await setSizes([17,11,24,9]);await checkGrid();
      await root.locator('.pref-body').evaluate(n=>n.scrollTop=0);
      await tapOrb(3,27,13);await selected('默认','晴海');
      await themes.nth(3).locator('span').tap();await selected('晴海','晴海');
      await themes.first().locator('span').tap();await selected('默认','默认');
      await root.getByLabel('界面字号',{exact:true}).scrollIntoViewIfNeeded();
      await shot(p,'settings-typography-narrow')
    }
    assert.equal(await root.locator('[data-key]').count(),0,path+' 仍有下级设置页');
    if(path==='environment')await root.getByText('授权项目',{exact:true}).waitFor();
    const bad=await root.evaluate(n=>[n,...n.querySelectorAll('.pref-row,.pref-body,.pref-group,.menu-item')].filter(x=>x.scrollWidth>x.clientWidth+2).map(x=>x.className));
    assert.deepEqual(bad,[],path+' 有水平溢出 '+bad.join(','));
    await shot(p,'settings-'+path);
    await root.getByLabel('返回设置',{exact:true}).click();
    await root.locator('[data-key="'+path+'"]').waitFor();
    if(path==='about')assert.ok(await root.locator('.pref-body').evaluate(n=>n.scrollTop>0),'返回时丢失设置目录位置')
  }
  await page(p,'list');
  const read=await page(q,'list');
  assert.equal(await read.getByLabel('会话分组',{exact:true}).isDisabled(),true);
  await root.getByLabel('会话分组',{exact:true}).selectOption('recent');await synced('group','recent');
  await root.getByLabel('会话排序',{exact:true}).selectOption('name');await synced('sort','name');
  await root.getByLabel('返回设置',{exact:true}).click();
  await root.locator('[data-key="translation"]').click();
  await root.getByLabel('回复译文语言',{exact:true}).selectOption('ja');await synced('replyLanguage','ja');
  await root.getByRole('switch',{name:'发送前自动翻译'}).check();await synced('translateSend',true);
  await root.getByLabel('发送译文语言',{exact:true}).selectOption('zh-TW');await synced('sendLanguage','zh-TW');
  await root.getByRole('switch',{name:'发送前自动翻译'}).uncheck();await synced('translateSend',false);
  await page(p,'chat');
  await root.getByLabel('追加消息方式',{exact:true}).selectOption('steer');await synced('followup','steer');
  await root.getByLabel('工具调用记录',{exact:true}).selectOption('none');
  assert.equal(await q.evaluate(()=>prefs.tools),'all');
  await root.getByRole('switch',{name:'Markdown 输入预览'}).check();
  await p.reload();await visible(p,'#home');await ready(p);
  assert.equal(await p.locator('html').getAttribute('data-font'),'serif');
  assert.equal(await p.evaluate(()=>renderBody('**正文**').textContent),'**正文**');
  await page(p,'providers');
  await root.getByRole('button',{name:'跟随主机',exact:true}).click();
  await root.getByRole('button',{name:'保存',exact:true}).click();
  assert.equal(await p.evaluate(()=>projectDefaults('all').host),true);
  await p.locator('#new').click();
  await p.waitForFunction(()=>S.create?.agent==='mock'&&S.create.model==='mock-large');
  await p.locator('#draft').fill('**草稿**');await visible(p,'#draft-preview strong');
  await p.locator('#draft').fill('');
  await p.locator('#back').click();
  await synced('group','recent');await synced('sort','name');await synced('replyLanguage','ja');await synced('followup','steer');
  await p.getByLabel('项目与筛选',{exact:true}).click();
  await p.locator('#sheet').getByText('项目管理',{exact:true}).click();
  await visible(p,'#sheet .pref-path');
  await p.locator('#sheet input[type=checkbox]').check();
  await p.locator('#sheet').getByText('没有独立工作树').waitFor();
  console.log('通过　设置迁移、两层导航、双设备同步与隔离、只读限制、项目管理')
}
