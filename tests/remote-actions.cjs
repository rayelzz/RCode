// 所有破坏性操作仅针对真实测试主机的临时项目，剪贴板使用页面内替身。
const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path');
module.exports=async({p,q,shot,visible,click,project})=>{
  const {chooseAgent}=require('./remote-picker.cjs');
  const press=name=>click(p,name);
  const snap=async name=>{await p.waitForTimeout(240);await shot(p,name)};
  const write=async text=>{await p.locator('#draft').fill(text);await p.locator('#send:enabled').click()};
  const create=async(agent,text)=>{
    await p.locator('#new').click();await chooseAgent(p,agent);await write(text)
  };
  await p.evaluate(()=>{
    Object.defineProperty(navigator,'clipboard',{configurable:true,value:{writeText:async text=>window.copied=text}})
  });
  await create('mock','生成示例文件并检查格式');
  await visible(p,'#ask button');
  await p.locator('#back').click();
  await visible(p,'#home .request-entry');
  assert.equal(await p.locator('#sessions .count').innerText(),'1');
  await snap('waiting-list');
  await p.locator('.request-entry').click();await press('允许一次');
  await visible(p,'#messages .assistant .tools');
  const reply=p.locator('#messages .assistant').last();
  await reply.getByRole('button',{name:'复制',exact:true}).click();
  assert.equal(await p.evaluate(()=>window.copied===[...S.items.values()].findLast(x=>x.complete).text),true);
  await reply.getByRole('button',{name:'翻译',exact:true}).click();
  await p.locator('.translation').filter({hasText:'[zh-CN]'}).waitFor();
  await snap('translation');
  await p.locator('.translation').getByText('译文',{exact:true}).waitFor();
  await reply.getByRole('button',{name:'翻译',exact:true}).click();
  await p.locator('#draft').fill('原有草稿');
  await press('回复这条回答');
  await visible(p,'#quoted .ref');
  assert.equal(await p.locator('#draft').inputValue(),'原有草稿');
  await press('移除引用');
  const selected=await p.evaluate(()=>{
    const range=document.createRange(),selection=getSelection();
    range.selectNodeContents(document.querySelector('#messages .assistant .body code'));
    selection.removeAllRanges();selection.addRange(range);
    return selection.toString()
  });
  assert.ok(selected.length);
  await press('引用到输入框');
  await visible(p,'#quoted .ref');
  assert.equal(await p.locator('#quoted .ref-text .grow span').last().innerText(),selected);
  await press('移除引用');
  console.log('通过　审批入口与角标、复制完整 Markdown、翻译、回答引用、选区引用');
  await press('查看第 1 轮的更改');
  await p.locator('#workspace .entry').filter({hasText:'mock-output.txt'}).click();
  await visible(p,'#diff .plus');
  await snap('turn-diff');
  await p.locator('#diff .plus').first().click({delay:630});
  await press('引用到对话');
  assert.match(await p.locator('#draft').inputValue(),/原有草稿[\s\S]*mock-output.txt:1/);
  await p.locator('#draft').fill('');
  await p.locator('#messages .tools [aria-label*="第 1 轮开始前"],#messages .tools [aria-label*="重新开始会话"]').first().click();
  await snap('revert');
  await press('保留文件');
  await p.locator('#messages .assistant').waitFor({state:'hidden'});
  assert.equal(await p.locator('#draft').inputValue(),'生成示例文件并检查格式');
  assert(fs.existsSync(path.join(project,'mock-output.txt')));
  await p.locator('#back').click();
  const entry=p.locator('#list .entry').first();
  await entry.click({delay:620});
  await press('归档');
  await p.locator('#toast button').click();await entry.waitFor();
  await entry.click({delay:620});await press('删除会话');await press('取消');
  assert.equal(await entry.count(),1);
  await entry.click({delay:620});await press('删除会话');await press('删除会话');
  await p.locator('#list .entry').waitFor({state:'hidden'});
  assert(fs.existsSync(path.join(project,'mock-output.txt')));
  console.log('通过　单轮差异、引用行号、保留文件回退、归档撤销与删除确认');
  await create('mock-codex','steady');
  await p.waitForFunction(()=>current()?.canSteer);
  for(const [index,text] of ['检查分页逻辑','补齐异常分支','确认空列表提示'].entries()){
    await write(text);
    await p.getByRole('button',{name:'排队 '+(index+1)+' 条',expanded:false}).waitFor();
    assert.equal(await p.locator('#queue .row:visible').count(),0)
  }
  await shot(p,'queue-pill');
  await press('排队 3 条');
  await p.locator('#queue').getByText('确认空列表提示').waitFor();
  await p.locator('#stop').click();await press('确认停止');
  await p.locator('#queue').getByText('继续',{exact:true}).waitFor();
  await press('排队 3 条，已暂停');
  await p.locator('.queue-list').waitFor({state:'hidden'});
  await press('排队 3 条，已暂停');
  await p.locator('#toast').waitFor({state:'hidden'});
  await snap('queue-held');
  for(const text of ['检查分页逻辑','补齐异常分支']){
    const row=p.locator('#queue .row').filter({hasText:text});
    await row.getByRole('button',{name:'删除'}).click();
    await row.waitFor({state:'detached'})
  }
  await press('继续');
  await p.locator('#messages .user').filter({hasText:'确认空列表提示'}).waitFor();
  await p.locator('#queue').waitFor({state:'hidden'});
  await visible(p,'#messages .assistant .tools');
  await p.locator('#back').click();
  console.log('通过　三条队列折叠和展开、停止后暂停、移除部分消息及继续队列');
  await create('mock-codex','steady');
  await p.waitForFunction(()=>current()?.canSteer);
  await write('这条要修改');
  await press('排队 1 条');
  await p.locator('#queue').getByRole('button',{name:'编辑'}).waitFor();
  await p.locator('#draft').fill('别丢这个草稿');
  await press('编辑');
  await p.locator('#draft').fill('改完立即发送');
  await press('保存排队消息');
  await p.locator('#queue').getByText('改完立即发送').waitFor();
  assert.equal(await p.locator('#draft').inputValue(),'别丢这个草稿');
  await snap('queue');
  await press('立即发送');
  await p.locator('#messages .assistant').filter({hasText:'first / 改完立即发送'}).waitFor();
  await p.locator('#back').click();
  await p.locator('#settings').click();await p.locator('[data-key="chat"]').click();
  await p.getByLabel('追加消息方式',{exact:true}).selectOption('steer');
  await q.waitForFunction(()=>prefs.followup==='steer');
  await p.locator('#sessions').click();await entry.click();
  assert.equal(await p.locator('#draft').inputValue(),'别丢这个草稿');
  await p.locator('#send:enabled').click();
  await press('保留草稿，返回核对');
  assert.equal(await p.locator('#draft').inputValue(),'别丢这个草稿');
  await write('steady');
  await p.waitForFunction(()=>current()?.canSteer);await write('按设置插话');
  await p.locator('#messages .assistant').filter({hasText:'first / 按设置插话'}).waitFor();
  console.log('通过　排队编辑与立即发送、主草稿恢复、主机共享发送偏好及插话');
  fs.writeFileSync(path.join(project,'long.ts'),'const city = "新加坡";\n'.repeat(60000)+'// 文件末尾');
  await p.locator('#more').click();await press('文件');
  await p.locator('#workspace .entry').filter({hasText:'long.ts'}).click();
  await visible(p,'.syntax-key');await press('下一段');
  await p.locator('#workspace .diff-jumps').waitFor({state:'hidden'});
  await visible(p,'#workspace .syntax-str');await press('上一段');
  await visible(p,'#workspace .syntax-str');
  await snap('source');
  console.log('通过　超过 1 MiB 的 UTF-8 文件分段、回看和代码着色')
};
