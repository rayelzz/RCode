// 数据只写入临时 HOME。真实驱动解析模型目录、额度和用量记录，页面通过网关订阅。
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
function seed({dir,data,project,otherProject,fixture}){
  Object.assign(fixture,{YCODE_USAGE_DELAY_MS:'150',YCODE_IMPORT_HOME:dir});
  const agents=JSON.parse(fs.readFileSync(path.join(data,'agents.json')));
  const codex=(id,displayName,levels,def)=>({
    id,model:id,displayName,isDefault:id==='gpt-6.3-astra',defaultReasoningEffort:def,
    supportedReasoningEfforts:levels.map(reasoningEffort=>({reasoningEffort,description:'Reasoning level: '+reasoningEffort})),
    serviceTiers:[{id:'fast',name:'Fast',description:'2x speed, increased usage'}]
  });
  const catalog=[codex('gpt-6.3-astra','GPT-6.3-Astra',['low','medium','high','xhigh','max','ultra','persistent'],'medium'),
    codex('gpt-6.2-sol','GPT-6.2-Sol',['minimal','low','medium','high'],'high'),
    codex('gpt-mini','GPT Mini',['low','medium','high'],'low')];
  const models=[{value:'default',resolvedModel:'claude-opus-5-5',displayName:'Claude Opus 5.5',supportsEffort:true,supportedEffortLevels:['low','medium','high','xhigh','max']},
    {value:'sonnet',resolvedModel:'claude-sonnet-5-5',displayName:'Claude Sonnet 5.5',supportsEffort:true,supportedEffortLevels:['low','medium','high','max']},
    {value:'haiku',resolvedModel:'claude-haiku-5-5',displayName:'Claude Haiku 5.5',supportsEffort:false}];
  agents[0].name='本地助手';
  Object.assign(agents[1],{name:'Codex',env:{MOCK_CODEX_MODELS:JSON.stringify(catalog),MOCK_CLI_QUOTA:'1'}});
  Object.assign(agents[2],{name:'Claude',env:{MOCK_CLAUDE_MODELS:JSON.stringify(models),MOCK_CLI_QUOTA:'1'}});
  const work={...agents[1],id:'mock-codex-work',name:'Codex 工作'};
  if(process.env.RCODE_TEST_CATALOG){
    const catalog=JSON.parse(fs.readFileSync(process.env.RCODE_TEST_CATALOG));
    work.env={...work.env,MOCK_CODEX_MODELS:JSON.stringify(catalog.map(o=>({...o,isDefault:!!o.isDefault})))}
  }
  agents.push(work);
  fs.writeFileSync(path.join(data,'agents.json'),JSON.stringify(agents));
  const logs=path.join(dir,'.claude','projects','mobile'),cache=path.join(data,'cache');
  fs.mkdirSync(logs,{recursive:true});fs.mkdirSync(cache,{recursive:true});
  const profiles=['claude-opus-5-5','claude-sonnet-5-5','claude-haiku-5-5'];
  const priced=Object.fromEntries(profiles.map(id=>[id,{id,cost:{input:5,output:25,cache_read:.5}}]));
  fs.writeFileSync(path.join(cache,'models.dev.json'),JSON.stringify({anthropic:{id:'anthropic',models:priced}}));
  fs.writeFileSync(path.join(cache,'models.dev.meta'),JSON.stringify({fetched_at:Math.floor(Date.now()/1000)}));
  const lines=[];
  function record(model,cwd,time,n){
    const key=String(lines.length);
    lines.push(JSON.stringify({type:'assistant',timestamp:time.toISOString(),sessionId:'test',cwd,requestId:'request-'+key,
      message:{id:'message-'+key,model,role:'assistant',usage:{input_tokens:n*1000,output_tokens:n*250,cache_read_input_tokens:n*4000}}}))
  }
  const now=new Date();
  for(let day=0;day<182;day++){
    const at=new Date(now);at.setDate(at.getDate()-day);
    profiles.forEach((m,k)=>record(m,project,at,1+(day*5+k*7)%(15-k*4)))
  }
  const yesterday=new Date(now);yesterday.setDate(now.getDate()-1);
  record(profiles[1],otherProject,yesterday,25);
  record('unrelated-project',path.join(dir,'private'),now,9999);
  fs.writeFileSync(path.join(logs,'session.jsonl'),lines.join('\n')+'\n')
}
async function verify({p,q,shot,click,visible,project}){
  const snap=async(page,name)=>{
    await page.waitForTimeout(250);
    assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth+1));
    await shot(page,name)
  };
  await p.locator('#projects button').filter({hasText:'订单服务'}).waitFor();
  assert.equal(await q.locator('#projects button').filter({hasText:'订单服务'}).count(),0);
  await click(p,'RCode');
  await p.locator('#new').click();
  assert.equal(await p.locator('#new-project .ell').innerText(),'RCode');
  await p.locator('#draft').fill('主项目里正在写的内容');
  await p.locator('#back').click();await click(p,'订单服务');await p.locator('#new').click();
  assert.equal(await p.locator('#draft').inputValue(),'');
  await p.locator('#draft').fill('订单项目的草稿');
  await p.locator('#new-project').click();
  await p.locator('#sheet .menu-item').getByText('RCode',{exact:true}).click();
  assert.equal(await p.locator('#draft').inputValue(),'主项目里正在写的内容');
  await p.locator('#draft').fill('');await p.locator('#back').click();
  assert.equal(await p.locator('#list .entry').count(),0);
  await click(p,'RCode');
  console.log('通过　列表筛选与新建项目联动、两个项目的独立草稿、第一条消息前不建会话');
  await p.locator('#usage-tab').click();
  await p.locator('.stacked-bars').waitFor();
  await p.locator('.heat-cell').last().waitFor();
  await click(p,'月');
  await p.waitForFunction(()=>usage.stats?.series.length>27);
  await snap(p,'usage');
  await click(p,'日');
  await p.waitForFunction(()=>usage.stats?.bucket==='hour'&&usage.stats.totals.req===3);
  assert.equal(await p.evaluate(()=>tokens(usage.stats.totals)),(1+8+1)*5250);
  await p.locator('.bar').last().click();
  assert.match(await p.locator('.bar-details').innerText(),/claude-/);
  await p.locator('.heat-cell').last().click();
  assert.equal(await p.locator('.heat-cell').count(),182);
  await click(p,'日');
  await p.locator('.stacked-bars').waitFor();
  await click(p,'筛选');await click(p,'应用');
  await p.locator('.stacked-bars').waitFor();
  await click(p,'筛选');
  await p.locator('input[list=usage-src]').focus();
  await p.locator('#usage-src option[value=claude]').waitFor({state:'attached'});
  await p.locator('#sheet [aria-label="关闭"]').click();
  await click(p,'来源');await p.locator('.rank-list .row').filter({hasText:'claude'}).waitFor();
  await click(p,'筛选');
  await p.locator('#sheet input[list=usage-model]').fill('claude-opus-5-5');
  await snap(p,'usage-filters');
  await click(p,'应用');
  await p.waitForFunction(()=>usage.stats?.totals.req===1);
  assert.equal(await p.evaluate(()=>tokens(usage.stats.totals)),5250);
  await q.locator('#usage-tab').click();await q.locator('.stacked-bars').waitFor();
  await click(q,'月');
  await q.waitForFunction(()=>usage.stats?.series.length>27);
  await snap(q,'usage-light');
  const all=await p.evaluate(()=>usage.heat.total);
  const restricted=await q.evaluate(()=>usage.heat.total);
  // 操作端切回全部模型，对照另一台只读设备只能看到一个项目的热力图。
  await p.locator('.range-row .chip').click();
  await click(p,'清除筛选');
  await p.waitForFunction(()=>usage.heat?.total>0);
  assert.equal((await p.evaluate(()=>usage.heat.total))-restricted,25*5250);
  assert(all<restricted);
  console.log('通过　授权范围内用量、跨日统计、热力图、模型筛选和排行');
  await p.locator('#new').click();
  const panel=p.locator('#option-panel');
  await require('./remote-picker.cjs').chooseAgent(p,'mock-codex');
  await p.locator('#draft').fill('先看下项目结构');
  await p.locator('#send').click();
  await visible(p,'.assistant .tools');
  await p.locator('#back').click();
  await p.locator('#usage-tab .warn-dot').waitFor();
  await p.locator('#usage-tab').click();await click(p,'额度');
  await p.locator('.quota').filter({hasText:'接近上限'}).first().waitFor();
  await snap(p,'quota');
  await click(p,'刷新用量');
  await p.locator('.quota').filter({hasText:'接近上限'}).first().waitFor();
  await click(q,'额度');await snap(q,'quota-light');
  await p.locator('#new').click();
  await p.locator('#draft').fill('请补上这条测试');
  await p.locator('#model').click();
  await panel.getByRole('tab',{name:'Codex',exact:true}).click();
  await panel.getByRole('option',{name:'GPT-6.3-Astra'}).click();
  await panel.getByRole('radio',{name:'persistent'}).waitFor();
  assert.equal(await panel.getByRole('radio').count(),7);
  await panel.getByRole('radio',{name:'高',exact:true}).click();
  await snap(p,'codex-seven');
  await panel.getByRole('radio',{name:'persistent'}).click();
  await panel.getByRole('option',{name:'GPT-6.2-Sol'}).click();
  await panel.getByRole('radio',{name:'高',checked:true}).waitFor();
  assert.equal(await panel.getByRole('radio').count(),4);
  assert.equal(await panel.getByText(/persistent/).count(),0);
  await panel.getByRole('option',{name:'GPT Mini'}).click();
  await panel.getByRole('radio',{name:'高',checked:true}).waitFor();
  assert.equal(await panel.getByRole('radio').count(),3);
  await p.setViewportSize({width:320,height:610});
  await panel.getByRole('option',{name:'GPT-6.3-Astra'}).click();
  await panel.getByRole('radio',{name:'persistent'}).click();
  await panel.getByRole('radio',{name:'persistent',checked:true}).waitFor();
  assert.equal(await panel.locator('.effort-track + .fast-mode').count(),1);
  await snap(p,'codex-narrow');
  await p.setViewportSize({width:320,height:532});
  await p.waitForFunction(()=>window.visualViewport.height<540);
  await snap(p,'codex-short');
  await panel.evaluate(n=>n.scrollTop=n.scrollHeight);
  assert(await panel.evaluate(n=>{
    const end=n.querySelector('.fast-mode').getBoundingClientRect().bottom;
    return end<=n.getBoundingClientRect().bottom&&(n.scrollHeight<=n.clientHeight+1||getComputedStyle(n).overflowY==='auto')
  }),'短屏无法滚到模型设置末尾');
  const fast=panel.getByRole('switch',{name:'快速模式'});
  const before=await fast.getAttribute('aria-checked');
  await fast.click();
  assert.notEqual(await fast.getAttribute('aria-checked'),before);
  await fast.click();
  await p.setViewportSize({width:320,height:610});
  await panel.getByRole('searchbox').fill('astra');
  await panel.getByRole('option',{name:'GPT-6.3-Astra'}).nth(1).waitFor();
  await snap(p,'global-search');
  await panel.getByRole('tab',{name:'Codex',exact:true}).click();
  await panel.locator('.account').click();
  await visible(p,'#usage .quota');
  await click(p,'回到对话');
  assert.equal(await p.locator('#draft').inputValue(),'请补上这条测试');
  console.log('通过　7、4、3 档，未知档、同档保留、回到默认、跨账号搜索、额度预警、返回保留草稿');
  await p.locator('#back').click();
  if(process.env.RCODE_TEST_CATALOG){
    await p.setViewportSize({width:390,height:844});await p.emulateMedia({colorScheme:'light'});
    await p.locator('#new').click();
    await p.locator('#model').click();
    await panel.locator('[data-agent="mock-codex-work"]').click();
    await panel.getByRole('option',{name:'GPT-6.3-Astra'}).click();
    await panel.getByRole('radio',{name:'高',exact:true}).click();
    await panel.getByRole('radio',{name:'高',checked:true}).waitFor();
    assert.equal(await panel.getByText(/Greater reasoning depth/).count(),0);
    await snap(p,'dev-catalog-390');
    await panel.getByRole('option',{name:'GPT-6.2-Sol'}).click();
    await panel.getByRole('radio',{name:'高',checked:true}).waitFor();
    assert.equal(await panel.getByRole('radio').count(),6);
    await panel.getByRole('option',{name:'GPT-6-Luna',exact:true}).click();
    await panel.getByRole('radio',{name:'高',checked:true}).waitFor();
    assert.equal(await panel.getByRole('radio').count(),5);
    await snap(p,'dev-catalog-luna');
    await panel.getByRole('option',{name:'GPT-6.3-Astra'}).click();
    await panel.getByRole('radio',{name:'高',checked:true}).waitFor();
    await panel.getByRole('button',{name:'完成'}).click();
    await p.locator('#draft').fill('');
    await snap(p,'dev-blank');
    await p.locator('#back').click();
    console.log('通过　DEV 目录中实际 9 项模型的展示以及 Astra、Sol、Luna 的 7 / 6 / 5 档')
  }
  await p.setViewportSize({width:390,height:844});
  await p.locator('#new').click();
  await require('./remote-picker.cjs').chooseAgent(p,'mock-claude');
  await p.locator('#draft').fill('看看项目里有哪些文件');
  await p.locator('#send:enabled').click();
  await visible(p,'.assistant .tools');
  await p.locator('#draft').focus();await p.locator('#model:enabled').click();
  await panel.getByRole('option',{name:/Opus/}).click();
  await panel.getByRole('radio',{name:'超高',exact:true}).click();
  await panel.getByRole('radio',{name:'超高',checked:true}).waitFor();
  assert.equal(await panel.getByRole('radio').count(),5);
  await snap(p,'claude-opus');
  await panel.getByRole('option',{name:/Sonnet/}).click();
  await panel.getByRole('radio',{name:'中',checked:true,exact:true}).waitFor();
  assert.equal(await panel.getByText(/超高/).count(),0);
  assert.equal(await panel.getByRole('radio').count(),4);
  await snap(p,'claude-sonnet');
  await panel.getByRole('option',{name:/Haiku/}).click();
  await panel.locator('.no-level').waitFor();
  assert.equal(await panel.getByRole('radio').count(),0);
  await snap(p,'claude-haiku');
  await panel.getByRole('button',{name:'完成'}).click();
  await p.locator('#back').click();
  console.log('通过　Claude 已有会话切换 5 档、4 档和无档位模型，缺档自动回到默认档');
  await p.locator('#work-tab').click();await click(p,'终端');await click(p,'打开终端');
  await click(p,'接管输入');await visible(p,'#workspace .xterm');
  await p.getByRole('button',{name:'正在控制'}).waitFor();
  await q.locator('#work-tab').click();await click(q,'终端');
  await q.locator('#workspace .menu-item').filter({hasText:'终端 1'}).click();
  await visible(q,'#workspace .xterm');
  await p.locator('.xterm-helper-textarea').focus();
  await p.keyboard.type('echo terminal-visible');await p.keyboard.press('Enter');
  await q.waitForFunction(()=>{
    const buffer=term?.x.buffer.active;
    if(!buffer)return false;
    for(let i=0;i<buffer.length;i++)if(buffer.getLine(i)?.translateToString(true)==='terminal-visible')return true;
    return false
  });
  assert.equal(await q.getByRole('button',{name:'接管输入'}).count(),0);
  assert.equal(await q.getByRole('button',{name:'新建终端'}).count(),0);
  console.log('通过　按项目打开工作区、只读查看已有终端，无输入和创建入口');
  await p.locator('#sessions').click();
  await p.locator('#list .entry').filter({hasText:'看看项目里有哪些文件'}).click({delay:600});
  await click(p,'置顶');await p.locator('#toast').filter({hasText:'已置顶'}).waitFor();
  await click(p,'订单服务');
  await p.locator('#new').click();
  assert.equal(await p.locator('#draft').inputValue(),'订单项目的草稿');
  await require('./remote-picker.cjs').chooseAgent(p,'mock');
  await p.locator('#draft').fill('检查退款流程并补齐测试');await p.locator('#send:enabled').click();
  await visible(p,'#ask button');await p.locator('#back').click();
  await click(p,'全部');
  await p.locator('#toast').waitFor({state:'hidden'});
  await p.locator('#home .request-entry').waitFor();
  await snap(p,'home');
  await q.locator('#sessions').click();
  assert.equal(await q.locator('#home .request-entry').count(),0);
  assert.equal(await q.locator('#sessions .count').count(),0);
  await p.locator('#home .request-entry').click();
  await click(p,'拒绝');
  console.log('通过　跨项目待审批、置顶、最近列表与另一台只读设备隔离')
}
module.exports={seed,verify};
