// 可选慢网回归。只在临时回环套接字上排队 TLS 数据，保持系统网络设置不变。
const net=require('node:net'),fs=require('node:fs'),path=require('node:path');
const {once}=require('node:events');
const assert=require('node:assert/strict');
const {execFileSync}=require('node:child_process');
const now=()=>performance.now();
const pause=ms=>new Promise(resolve=>setTimeout(resolve,ms));
const links=new Set();
let server,stamp,delays=[0,0],queued=[0,0],peak=0,written=[0,0];
function shape(ms,mbps){stamp={ms,mbps};delays=[0,0]}
function pipe(from,to,lane){
  from.on('data',data=>{
    const finish=Math.max(now()+stamp.ms/2,delays[lane])+data.length*8/(1000*stamp.mbps);
    delays[lane]=finish;queued[lane]+=data.length;peak=Math.max(peak,...queued);
    if(queued[lane]>512*1024)from.pause();
    setTimeout(()=>{
      queued[lane]-=data.length;
      if(!to.destroyed){to.write(data);written[lane]+=data.length}
      if(!from.destroyed&&queued[lane]<256*1024)from.resume()
    },Math.max(0,finish-now()))
  });
  from.on('error',()=>from.destroy());from.on('close',()=>{links.delete(from);to.destroy()});
}
async function network(backend){
  shape(100,10);
  server=net.createServer(client=>{
    const source=net.connect(backend,'127.0.0.1');
    links.add(client);links.add(source);pipe(client,source,0);pipe(source,client,1)
  });
  server.listen(0,'127.0.0.1');await once(server,'listening');return server.address().port
}
function stop(){for(const c of links)c.destroy();server?.close()}
function history(run,dir,data,project,id){
  const code=`
import sqlite3,sys,time
db=sqlite3.connect(sys.argv[1]);t=int(time.time())
db.execute("INSERT INTO threads(id,project_id,title,agent_id,created,updated,turns,items,last_seq) VALUES (1,?,'长历史验证','mock',?,?,500,1000,1000)",(int(sys.argv[2]),t,t))
db.executemany("INSERT INTO items(thread_id,seq,kind,status,resolved,text) VALUES (1,?,?,1,1,?)",[(i,1 if i%2 else 2,'第 %d 条消息 · 验证按需加载'%i) for i in range(1,1001)])
db.commit()
`;
  run('/usr/bin/python3',['-c',code,path.join(data,'state.sqlite'),id]);
  fs.writeFileSync(path.join(project,'large.bin'),Buffer.alloc(16*1024*1024,65));
}
function stats(a){
  const sorted=[...a].sort((x,y)=>x-y);
  const q=p=>sorted[Math.ceil(p*a.length)-1];
  return {n:a.length,median:q(.5),p95:q(.95),max:sorted.at(-1)}
}
async function measure({page,config,login,data}){
  const rounds=Number(process.env.RCODE_TEST_ROUNDS||30);
  const rss=()=>Number(execFileSync('ps',['-o','rss=','-p',fs.readFileSync(path.join(data,'run/core.pid'),'utf8').trim()],{encoding:'utf8'}));
  const results=[];
  const mark=(i,v)=>{v.round=i+1;v.rssKiB=rss();v.queued=peak;v.up=written[0];v.down=written[1];results.push(v);peak=0;written=[0,0];console.log(JSON.stringify(v))};
  const history=page.getByText('长历史验证',{exact:true}).first();
  await login(page,config,2);
  for(let i=0;i<rounds;i++){
    const start=now();
    await page.reload({waitUntil:'domcontentloaded'});
    await history.waitFor({timeout:18000});
    const list=now();
    await history.click();
    await page.getByText('第 1000 条消息',{exact:false}).first().waitFor();
    const initial=now();
    assert.equal(await page.locator('#messages article').count(),40);
    if(i===0){
      await page.getByText('加载更早的消息').click();
      await page.getByText('第 897 条消息',{exact:false}).first().waitFor();
      assert.equal(await page.locator('#messages article').count(),104)
    }
    await page.context().setOffline(true);
    await page.locator('#banner').waitFor();
    const resumed=now();
    await page.context().setOffline(false);
    await page.locator('#banner').waitFor({state:'hidden'});
    await page.getByText('第 1000 条消息',{exact:false}).first().waitFor();
    mark(i,{list:Math.round(list-start),page:Math.round(initial-list),reconnect:Math.round(now()-resumed)})
  }
  const chrome=page.context();
  const uploader=await chrome.newPage(),terminal=await chrome.newPage();
  for(const other of [uploader,terminal]){
    other.setDefaultTimeout(22000);
    await other.goto(config.origin);await other.getByText('长历史验证',{exact:true}).first().click();
  }
  await terminal.locator('#more').click();
  await terminal.getByRole('button',{name:'终端',exact:true}).click();
  await terminal.getByRole('button',{name:'打开终端',exact:true}).click();
  await terminal.getByRole('button',{name:'接管输入',exact:true}).click();
  await terminal.getByRole('button',{name:'正在控制',exact:true}).waitFor();
  await terminal.locator('.xterm-helper-textarea').focus();
  await terminal.keyboard.type("i=0; while [ $i -lt 800 ]; do printf 'line %s %0512d\\n' $i $i; i=$((i+1)); sleep 0.25; done");
  await terminal.keyboard.press('Enter');
  shape(200,1);
  await uploader.locator('#picker').setInputFiles({name:'parallel.dat',mimeType:'application/octet-stream',buffer:Buffer.alloc(24*1024*1024,66)});
  await uploader.locator('#attachments button').waitFor();
  await page.locator('#back').click();
  page.setDefaultTimeout(22000);
  peak=0;written=[0,0];
  const ask=page.locator('#ask').getByRole('button',{name:'拒绝',exact:true});
  for(let i=0;i<rounds;i++){
    if(i===0){
      await page.locator('#new').click();
      await require('./remote-picker.cjs').chooseAgent(page,'mock');
      await page.locator('#draft').fill('测量并发审批');
      await page.locator('#send').click()
    }else{
      await page.locator('#draft').fill('下一轮审批 '+i);
      await page.locator('#send').click()
    }
    await ask.waitFor();
    const start=now();
    await ask.click();
    await page.locator('#toast').filter({hasText:'审批已提交'}).waitFor();
    const elapsed=Math.round(now()-start);
    await page.locator('#stop').waitFor({state:'hidden'});
    const progress=await uploader.locator('#attachments button').innerText();
    assert(progress.includes('%'),'上传提前停止，测试未覆盖并发');
    await terminal.locator('.xterm').waitFor();
    mark(i,{approval:elapsed,uploadPercent:progress.match(/(\d+)%/)?.[1]});
    await page.locator('#toast').filter({hasText:'审批已提交'}).waitFor({state:'hidden'});
    await pause(30)
  }
  for(const metric of ['list','page','reconnect','approval','rssKiB','queued']){
    console.log(metric,JSON.stringify(stats(results.map(v=>v[metric]).filter(v=>v!=null))))
  }
  console.log('吞吐记录',JSON.stringify({up:results.reduce((s,x)=>s+x.up,0),down:results.reduce((s,x)=>s+x.down,0)}));
}
module.exports={network,stop,history,measure};
