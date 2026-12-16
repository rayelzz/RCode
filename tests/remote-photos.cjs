// 用不同宽高和编号验证每格打开的是自己的附件，不依赖真实图片和账号。
const assert=require('node:assert/strict');
module.exports=async function photoGroups(p,q,shot){
  const images=await p.evaluate(()=>Array.from({length:12},(_,i)=>{
    const c=document.createElement('canvas'),ctx=c.getContext('2d');
    c.width=480+i;c.height=i%2?320:560;
    ctx.fillStyle=['#346296','#884c59','#16766e','#a7662c','#59468c'][i%5];
    ctx.fillRect(0,0,c.width,c.height);
    ctx.fillStyle='#fff';ctx.font='bold 76px system-ui';ctx.textAlign='center';ctx.textBaseline='middle';
    ctx.fillText(String(i+1),c.width/2,c.height/2);
    return c.toDataURL().split(',')[1]
  }));
  const counts=[3,2,4,5,12];
  for(const [index,n] of counts.entries()){
    const text=n+' 张图片';
    const files=images.slice(0,n).map((b,i)=>({name:'图'+(i+1)+'.png',mimeType:'image/png',buffer:Buffer.from(b,'base64')}));
    if(n===3)files.splice(1,0,{name:'说明.md',mimeType:'text/plain',buffer:Buffer.from('附件说明')});
    await p.locator('#draft').fill(text);
    await p.locator('#picker').first().setInputFiles(files);
    await p.locator('#attachments button').filter({hasText:'图'+n+'.png'}).waitFor();
    await p.locator('#send:enabled').click();
    if(n===3)await q.locator('.entry').first().click();
    const grid='#messages .user .photo-grid[data-count="'+n+'"]';
    await p.locator(grid).waitFor();
    const allow=p.getByRole('button',{name:'允许一次',exact:true});
    await Promise.race([allow.first().waitFor(),p.locator('.assistant .tools').nth(index).waitFor()]);
    if(await allow.count())await allow.first().click();
    for(const page of [p,q]){
      await page.locator('.assistant .tools').nth(index).waitFor();
      const card=page.locator(grid);
      await card.scrollIntoViewIfNeeded();
      await card.locator('img').nth(n-1).waitFor();
      await page.waitForFunction(selector=>Array.from(document.querySelector(selector).children).every(b=>b.querySelector('img')?.naturalWidth),grid);
      const data=await card.evaluate(g=>{
        const rect=e=>{const {x,y,width:w,height:h}=e.getBoundingClientRect();return {x,y,w,h}};
        return {box:rect(g),body:rect(g.nextElementSibling),cells:Array.from(g.children,b=>({...rect(b),id:b.querySelector('img').naturalWidth-480})),
          overflow:g.scrollWidth-g.clientWidth,files:g.parentNode.querySelectorAll('.sent-file').length}
      });
      const {cells:a,box:b}=data;
      assert.equal(data.files,n===3?1:0);assert.equal(data.overflow,0);
      assert.deepEqual(a.map(x=>x.id),Array.from({length:n},(_,i)=>i));
      assert(b.w<=320&&data.body.y>=b.y+b.h);
      const near=(x,y)=>assert(Math.abs(x-y)<1.1,x+' 应接近 '+y);
      near(a[0].x,b.x);near(a[1].x+a[1].w,b.x+b.w);
      near(a[0].x+a[0].w+1,a[1].x);
      if(n===3){near(a[0].w,(b.w-1)*.6);near(a[0].h,b.h);near(a[1].y+a[1].h+1,a[2].y);near(a[1].x,a[2].x)}
      else{
        near(a[0].w,a[1].w);
        for(let i=2;i<n;i++)near(a[i].y,a[i-2].y+a[i-2].h+1);
        if(n%2)near(a[n-1].w,b.w);
      }
      if(n===2||n===3)await shot(page,'photos-'+n+(page===p?'-dark':'-light'));
      for(const i of n<4?a.map((_,i)=>i):[n-1]){
        await card.locator('button').nth(i).click();
        const img=page.locator('#sheet .photo-pane img');
        await img.evaluate(e=>e.decode());
        assert.equal(await img.evaluate(e=>e.naturalWidth),480+i);
        if(n===3&&i===0){
          const box=await img.boundingBox(),x=box.x+box.width/2,y=box.y+box.height/2;
          const slide=async dx=>{
            await page.mouse.move(x,y);await page.mouse.down();
            await page.mouse.move(x+dx,y,{steps:8});await page.mouse.up();
            await img.evaluate(e=>e.decode());return img.evaluate(e=>e.naturalWidth)
          };
          assert.equal(await slide(-94),481);
          await page.getByRole('button',{name:'放大',exact:true}).click();
          assert.equal(await slide(94),481);
          await page.getByRole('button',{name:'适应屏幕',exact:true}).click();
          assert.equal(await slide(94),480)
        }
        await page.getByRole('button',{name:'关闭',exact:true}).last().click()
      }
    }
    console.log('通过　双端 '+text+' 自动排版及逐张查看')
  }
  // 清空前端缓存后从主机重新读历史，窄屏仍按消息分组。
  await q.setViewportSize({width:320,height:640});
  await q.reload();
  await q.locator('.entry').first().click();
  for(const n of counts){
    const grid=q.locator('#messages .user .photo-grid[data-count="'+n+'"]');
    await grid.scrollIntoViewIfNeeded();
    await grid.locator('img').nth(n-1).waitFor();
    assert(await grid.evaluate(g=>g.getBoundingClientRect().right<=innerWidth&&g.scrollWidth===g.clientWidth))
  }
  console.log('通过　320 像素窄屏重新加载历史图片组')
}
