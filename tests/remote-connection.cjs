// 仅拦截隔离测试主机的环境检查，保留真实的授权、断线重试和同步过程。
const assert=require('node:assert/strict');
module.exports=async({p,q,shot})=>{
  const path='**/.well-known/rcode/environment';
  const banner=p.locator('#banner'),pill=banner.locator('button');
  const connected=async page=>{
    await page.locator('#home').waitFor();
    await page.locator('#banner').waitFor({state:'hidden'});
    assert.equal(await page.locator('#home header button').count(),1);
    assert.ok(await page.getByRole('button',{name:'搜索会话',exact:true}).isVisible())
  };
  await connected(p);await connected(q);await shot(p,'home');
  // 覆盖打开页面和已有会话切回前台。重试不应重置计时或闪现旧的离线横幅。
  let release;
  const slow=new Promise(resolve=>release=resolve);
  await p.route(path,async route=>{await slow;await route.continue()});
  await p.reload({waitUntil:'domcontentloaded'});
  await p.waitForTimeout(2450);
  assert.equal(await banner.isVisible(),false);
  assert.doesNotMatch(await p.locator('body').innerText(),/正在.*连接|正在核对主机/);
  await banner.waitFor({timeout:1800});
  const ms=await p.evaluate(()=>performance.now()-performance.getEntriesByType('navigation')[0].domContentLoadedEventStart);
  assert.ok(ms>=2980,'连接提示过早出现');
  assert.equal(await pill.innerText(),'正在连接电脑');
  assert.ok(await pill.isDisabled());
  await shot(p,'connecting');
  release();await connected(p);await p.unroute(path);
  console.log('通过　慢连接 '+Math.round(ms)+' ms 才显示，连接成功自动隐藏');
  await p.route(path,route=>route.abort('connectionfailed'));
  await p.evaluate(()=>window.dispatchEvent(new Event('online')));
  await p.waitForTimeout(2200);assert.equal(await banner.isVisible(),false);
  await banner.waitFor({timeout:2000});
  assert.ok(await pill.isEnabled());
  assert.match(await pill.innerText(),/失败.*重试/);
  await shot(p,'failed');
  await p.unroute(path);await pill.click();await connected(p);
  await q.context().setOffline(true);
  await q.locator('#banner button:enabled').waitFor();
  await shot(q,'offline');
  await q.context().setOffline(false);await connected(q);
  assert.equal(await banner.isVisible(),false);
  console.log('通过　连续失败后可手动重试，断网恢复自动清除提示，正常连接无常驻电脑按钮')
};
