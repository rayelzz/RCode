// 双端读同一发布结果，确认页面来源隔离、流式刷新不重建、全屏和历史恢复。
const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path');
module.exports=async({p,q,click,shot,visible,data})=>{
  await p.locator('#new').click();
  await require('./remote-picker.cjs').chooseAgent(p,'page-agent');
  await p.locator('#draft').fill('生成可视化原稿');
  await p.locator('#send').click();
  await q.locator('.entry').first().click();
  await visible(p,'.message.visual').catch(e=>{
    const result=path.join(data,'results.json');
    if(fs.existsSync(result))console.error('模拟调用结果',JSON.parse(fs.readFileSync(result)).failure);
    throw e
  });
  for(const [id,page] of [['chromium',p],['webkit',q]]){
    const primary=page.locator('.message.visual > iframe');
    const child=primary.contentFrame();
    const button=child.locator('#demo,#master,[data-scene="translate"]').first();
    await button.waitFor();
    const winter=await child.locator('#master').count(),translation=await child.locator('[data-scene="translate"]').count();
    const kind=winter?'winter':translation?'quick':'counter';
    const turn=page.locator('.work-title');
    await page.locator('.work-title[aria-expanded=false]').waitFor();
    assert.equal(await page.locator('.message.tool:visible').count(),0);
    await turn.click();
    await page.locator('.work-group').click();
    assert.equal(await page.locator('.message.tool:visible').count(),2);
    await turn.click();
    assert.equal(await primary.getAttribute('sandbox'),'allow-scripts allow-forms');
    assert.equal(await button.evaluate(()=>{try{return parent.document.title}catch{return '隔离'}}),'隔离');
    const src=await primary.getAttribute('src');
    const unauthorized=await page.context().request.get(new URL(src,page.url()).href);
    assert.notEqual(unauthorized.status(),200);
    const invalid=new URL(src,page.url());
    invalid.searchParams.set('seq','999999');
    const refused=page.waitForResponse(invalid.href);
    await page.evaluate(url=>{
      const f=document.createElement('iframe');
      f.hidden=true;f.id='invalid';f.sandbox='allow-scripts allow-forms';f.src=url;
      document.body.append(f)
    },invalid.href);
    assert.equal((await refused).status(),404);
    await page.locator('#invalid').evaluate(f=>f.remove());
    assert.equal(await button.evaluate(()=>document.documentElement.scrollWidth<=innerWidth+1),true);
    if(winter){
      await button.click();
      assert.equal(await button.getAttribute('aria-checked'),'false');
      await button.click();
      await child.locator('[data-scene="ask"]').click()
    }else if(translation){
      await child.locator('[data-scene="ocr"]').click();
      await child.locator('[data-scene="ocr"][aria-pressed="true"]').waitFor();
      await button.click();
      await child.locator('[data-do="language"]').click();
      await child.locator('[data-do="lang-日语"]').click();
      await child.locator('.answer').filter({hasText:'新しい RCode'}).waitFor()
    }else await button.click();
    async function changed(original){
      if(winter)assert.equal(await child.locator('[data-scene="ask"]').getAttribute('aria-pressed'),String(!original));
      else if(translation)assert.match(await child.locator('[data-do="language"]').innerText(),original?/英语/:/日语/);
      else assert.equal(await button.innerText(),original?'0':'1')
    }
    await changed(false);
    await page.evaluate(()=>showHistory());
    await page.evaluate(()=>new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve))));
    await changed(false);
    await shot(page,id+'-'+kind+'-inline');
    await click(page,'全屏查看');
    await page.frameLocator('.rv-dialog iframe').locator('#demo,#master,[data-scene="translate"]').first().waitFor();
    await click(page,'放大');
    assert.equal(await page.locator('[aria-label="重置缩放"]').innerText(),'125%');
    await shot(page,id+'-'+kind+'-full');
    await click(page,'重置缩放');
    await click(page,'关闭');
    await changed(false);
    await page.locator('#back').click();
    await page.locator('.entry').first().click();
    await button.waitFor();
    await changed(true);
    console.log('通过',id,kind,'交互、权限、重绘、全屏、历史回放')
  }
}
