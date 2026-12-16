// 两个隔离浏览器、真实 HTTPS/WSS、真实 C99 后台和模拟模型。测试证书只在临时目录使用。
const {chromium,webkit}=require(process.env.RCODE_TEST_PLAYWRIGHT||'playwright');
const fs=require('node:fs'),path=require('node:path'),os=require('node:os'),net=require('node:net');
const {spawn,execFileSync}=require('node:child_process');
const {once}=require('node:events');
const assert=require('node:assert/strict');
const dir=fs.mkdtempSync('/tmp/rcode-browser-');
const root=path.resolve(__dirname,'..');
const kit=path.resolve(process.argv[2]||'build-dev/host');
const shots=process.env.RCODE_TEST_SHOTS;
const bench=process.env.RCODE_TEST_NETWORK?require('./remote-network.cjs'):null;
const design=!!process.env.RCODE_TEST_DESIGN;
const project=path.join(dir,design?'RCode':'project'),data=path.join(dir,'data');
const otherProject=design?path.join(dir,'订单服务'):null;
const fixture={HOME:dir,TMPDIR:dir,PATH:'/usr/bin:/bin',SHELL:'/bin/sh',GIT_CONFIG_GLOBAL:'/dev/null',YCODE_NO_TRAY:'1',RCODE_DATA_DIR:data,LANG:'en_US.UTF-8'};
const executable=path.join(kit,'rcode-remote');
// 可选第三个参数传入 RCode.app，验证直接复用本机工作台后台。
function startHost(){
  if(process.argv[3]){
    const app=path.resolve(process.argv[3]);
    return child(path.join(app,'Contents/MacOS',path.basename(app,'.app')),['--core'])
  }
  return child(path.join(kit,'rcode-host'),['serve'])
}
const run=(bin,args,opts={})=>execFileSync(bin,args,{encoding:'utf8',env:fixture,stdio:['ignore','pipe','pipe'],...opts});
const cli=(...args)=>JSON.parse(run(executable,args));
const delay=n=>new Promise(r=>setTimeout(r,n));
const tasks=[],browsers=[],errors=[];
let secondHost;
function child(bin,args){
  const c=spawn(bin,args,{env:fixture,stdio:['ignore','pipe','pipe']});
  c.stderr.on('data',b=>{if(process.env.RCODE_TEST_DEBUG)process.stderr.write(b)});
  tasks.push(c);return c;
}
async function eventually(fn){
  const end=Date.now()+10000;
  do{try{const result=await fn();if(result)return result}catch(e){if(Date.now()>=end)throw e}await delay(80)}while(Date.now()<end);
  throw Error('等待测试服务就绪超时')
}
async function getPort(){
  const s=net.createServer();s.listen(0,'127.0.0.1');await once(s,'listening');const p=s.address().port;s.close();return p
}
function seed(agent,enabled){
  const code=`
import os,struct,pathlib,socket,re,sys
root=pathlib.Path(os.environ['RCODE_DATA_DIR'])
header=re.sub(r'/\\*.*?\\*/','',pathlib.Path('src/proto/msg.h').read_text(),flags=re.S)
part=header.split('CMD_NONE =',1)[1].split('}',1)[0]
kinds={key:101+i for i,key in enumerate(re.findall(r'CMD_[A-Z_0-9]+',part))}
s=socket.socket(socket.AF_UNIX);s.settimeout(5);s.connect(str(root/'run/core.sock'))
def send(kind,*ss,i1=0,i2=0):
 b=struct.pack('<IqqiQQiii',kinds[kind],0,0,0,0,0,1 if kind=='CMD_HELLO' else i1,i2,0)
 for x in list(ss)+[None]*(5-len(ss)):
  b+=struct.pack('<I',len(x.encode()))+x.encode() if x is not None else b'\\xff'*4
 s.sendall(struct.pack('<I',len(b))+b)
send('CMD_HELLO',(root/'run/core.token').read_text().strip(),'local')
if sys.argv[1]=='--switch':
 send('CMD_AGENT_ACCOUNT',sys.argv[2],i1=5,i2=int(sys.argv[3]))
 s.recv(1024)
 sys.exit()
for project in sys.argv[1:]: send('CMD_ADD_PROJECT',project)
${process.env.RCODE_TEST_SETTINGS?`send('CMD_SETTINGS_SET','chat.defaultAgent','"mock"')
send('CMD_SETTINGS_SET','chat.defaultModel','"mock-large"')`:''}
s.recv(1024)
`;
  const args=agent?['--switch',agent,enabled?'1':'0']:[project,...otherProject?[otherProject]:[]];
  run('/usr/bin/python3',['-c',code,...args],{cwd:root})
}
async function prepare(){
  for(const d of [project,data])fs.mkdirSync(d);
  const git=(...args)=>run('/usr/bin/git',['-C',project,...args]);
  git('init','-q');
  fs.writeFileSync(path.join(project,'README.md'),'Hello RCode\n');
  git('add','README.md');git('-c','user.name=Test','-c','user.email=test@example.invalid','commit','-qm','first');
  fs.appendFileSync(path.join(project,'README.md'),'手机文件预览\n');
  fs.writeFileSync(path.join(data,'agents.json'),JSON.stringify(['acp','codex','claude'].map((driver,i)=>({id:i?'mock-'+driver:'mock',name:'测试 '+driver,command:'/usr/bin/python3',args:['-I',path.join(__dirname,'mock_'+driver+'.py')],...(i?{driver}:{})}))));
  if(design){
    fs.mkdirSync(otherProject);
    require('./remote-design.cjs').seed({dir,data,project,otherProject,fixture})
  }
  if(process.env.RCODE_TEST_VISUAL){
    fs.writeFileSync(path.join(data,'agents.json'),JSON.stringify([{id:'page-agent',driver:'claude',name:'交互原稿',command:'/usr/bin/python3',args:['-I',path.join(__dirname,'rcode-visual.py'),'--mock']}]));
    if(process.env.RCODE_VISUAL_SAMPLE)fs.copyFileSync(process.env.RCODE_VISUAL_SAMPLE,path.join(data,'sample.html'));
    else fs.writeFileSync(path.join(data,'sample.html'),'<button id="demo" onclick="this.textContent=String(+this.textContent+1)">0</button><style>body{height:142px;color:var(--foreground)}</style>');
  }
  const cert=path.join(dir,'server.pem'),key=path.join(dir,'key.pem');
  const openssl=fs.existsSync('/opt/homebrew/bin/openssl')?'/opt/homebrew/bin/openssl':'/usr/bin/openssl';
  run(openssl,['req','-x509','-newkey','rsa:2048','-nodes','-days','1','-subj','/CN=127.0.0.1','-addext','subjectAltName=IP:127.0.0.1','-keyout',key,'-out',cert]);
  const first=startHost();
  await eventually(()=>fs.existsSync(path.join(data,'run/core.sock')));
  seed();
  const projects=await eventually(()=>{
    const list=cli('devices').projects;
    if(design&&list.length<2)return null;
    return list.find(p=>path.basename(p.path)===path.basename(project))
  });
  if(bench){
    first.kill('SIGKILL');await once(first,'exit');
    bench.history(run,dir,data,project,projects.project);
    startHost();
    await eventually(()=>cli('inspect').running);
  }
  const port=await getPort(),addr='127.0.0.1:'+port;
  const origin='https://127.0.0.1:'+(bench?await bench.network(port):port);
  const config=cli('mobile','start','--origin',origin,'--listen',addr,'--cert',cert,'--key',key,'--label','工作主机 A');
  assert(config.running);
  const manager=child(executable,['manage','--print-url']);
  const link=String((await once(manager.stdout,'data'))[0]).trim();
  return {origin,manager:link,project:projects.project,identity:config.environment,fp:config.fingerprint,cert,key}
}
async function create(browser,opts){
  const ctx=await browser.newContext({ignoreHTTPSErrors:true,locale:'zh-CN',...opts});
  const page=await ctx.newPage();
  page.setDefaultTimeout(9000);
  page.on('pageerror',e=>{errors.push(e.message);console.error('脚本错误',e.message)});
  page.on('console',m=>{if(m.type()==='error'&&process.env.RCODE_TEST_DEBUG)console.error('控制台',m.text().split('http')[0].slice(0,150))});
  return page
}
async function shot(page,name){
  if(shots){fs.mkdirSync(shots,{recursive:true});await page.screenshot({path:path.join(shots,name+'.png'),animations:'disabled'})}
}
const visible=async(page,sel)=>page.locator(sel).first().waitFor({state:'visible'});
const click=async(page,name)=>page.getByRole('button',{name,exact:true}).first().click();
async function login(page,config,role,owner){
  const all=design&&role===2;
  const invite=cli('mobile','invite','--project',all?'0':config.project,...(role===2?['--operate']:[]));
  if(role===1){
    await page.goto(config.origin);
    await click(page,'使用一次性链接');
    const link=page.getByLabel('一次性链接',{exact:true});
    await link.fill(invite.link.replace(config.identity,'0'.repeat(32)));
    await click(page,'核对工作主机');
    await page.locator('#toast').filter({hasText:'其他工作主机'}).waitFor();
    await link.fill(invite.link);
    await click(page,'核对工作主机');
  }else await page.goto(invite.link);
  assert(!page.url().includes('pair='));
  await click(page,'申请配对');
  await visible(page,'.code');
  await page.getByText(all?'全部普通项目，含今后新增的项目':'仅限主机选定的项目',{exact:true}).waitFor();
  const pending=cli('mobile','pending');
  assert.equal(pending.code,await page.locator('.code').innerText());
  if(owner)await owner(pending);
  else cli('mobile','approve','--device',pending.device);
  await visible(page,'#home');
  assert.equal(await page.locator('#role').innerText(),role===2?'可操作':'只读');
  assert.equal((await page.context().cookies()).some(c=>c.httpOnly&&c.secure&&c.sameSite==='Strict'),true);
  return pending.device
}
async function differentHost(page,config){
  const addr='127.0.0.1:'+await getPort(),origin='https://'+addr;
  const home=path.join(dir,'hostB');fs.mkdirSync(home);
  const env={...fixture,RCODE_DATA_DIR:home};
  const admin=(...args)=>JSON.parse(run(executable,args,{env}));
  const other=spawn(path.join(kit,'rcode-host'),['serve'],{env,stdio:'ignore'});
  tasks.push(other);
  await eventually(()=>admin('inspect').running);
  secondHost=admin;
  const state=admin('mobile','start','--origin',origin,'--listen',addr,'--cert',config.cert,'--key',config.key,'--label','工作主机 B');
  assert.notEqual(state.environment,config.identity);
  const tab=await page.context().newPage(),seen=[];
  tab.on('request',r=>seen.push(r));
  await tab.goto(origin+'/?env='+config.identity+'&fp='+config.fp);
  await tab.getByText('当前地址指向了另一台工作主机。',{exact:false}).waitFor({timeout:5500});
  for(const req of seen){
    assert(!req.url().includes('/v1/'),'错误主机收到了业务接口请求');
    assert(!(await req.allHeaders()).cookie,'错误主机收到了原会话凭据')
  }
  await tab.close();
  console.log('通过　同机第二个 HTTPS 入口返回其他环境，登录凭据和工作请求都没有发出')
}
async function test(){
  const config=await prepare();
  const chrome=await chromium.launch({headless:true});browsers.push(chrome);
  const safari=await webkit.launch({headless:true});browsers.push(safari);
  const manager=await create(chrome,{viewport:{width:1160,height:808}});
  const swap=[process.env.RCODE_TEST_PARITY,process.env.RCODE_TEST_DESIGN,process.env.RCODE_TEST_PICKER,process.env.RCODE_TEST_MOBILE].includes('webkit');
  const p=await create(swap?safari:chrome,{isMobile:true,hasTouch:true,viewport:{width:390,height:844},colorScheme:'dark'});
  const q=await create(swap?chrome:safari,{isMobile:true,hasTouch:true,viewport:{width:360,height:720},colorScheme:'light'});
  try{
    if(bench){await bench.measure({page:p,config,login,data});return}
    await manager.goto(config.manager);
    await click(manager,'手机和网页');
    await visible(manager,'#content .badge');
    await shot(manager,'manager');
    await click(manager,'生成一次性二维码');
    await visible(manager,'img[alt="手机配对二维码"]');
    await manager.locator('img[alt="手机配对二维码"]').evaluate(i=>i.decode());
    console.log('通过　本机管理身份、项目、生成一次性二维码');
    const device=await login(p,config,2);
    const reader=await login(q,config,1);
    if(process.env.RCODE_TEST_CONNECTION){
      await require('./remote-connection.cjs')({p,q,shot});
      assert.deepEqual(errors,[]);return
    }
    if(process.env.RCODE_TEST_GESTURES){
      await require('./remote-gestures.cjs')({p,q,shot,visible,click,project});
      assert.deepEqual(errors,[]);return
    }
    if(process.env.RCODE_TEST_SETTINGS){
      await require('./remote-settings.cjs')({p,q,shot,visible});
      assert.deepEqual(errors,[]);return
    }
    if(process.env.RCODE_TEST_ACTIONS){
      await require('./remote-actions.cjs')({p,q,shot,visible,click,project});
      assert.deepEqual(errors,[]);return
    }
    if(process.env.RCODE_TEST_DESIGN){
      await require('./remote-design.cjs').verify({p,q,shot,visible,click,project});
      assert.deepEqual(errors,[]);return
    }
    if(process.env.RCODE_TEST_PICKER){
      await require('./remote-picker.cjs').checkPicker({p,q,shot,switchAgent:seed});
      assert.deepEqual(errors,[]);
      return
    }
    if(process.env.RCODE_TEST_PARITY){
      await require('./remote-parity.cjs')({p,q,click,shot,visible});
      assert.deepEqual(errors,[]);
      return
    }
    if(process.env.RCODE_TEST_VISUAL){
      await require('./remote-visual.cjs')({p,q,click,shot,visible,data});
      cli('mobile','revoke','--device',reader);
      await q.getByText('从工作主机扫码加入').waitFor();
      assert.equal(await q.locator('#messages iframe').count(),0);
      assert.equal(await p.locator('#messages iframe').count(),1);
      assert.deepEqual(errors,[]);
      console.log('通过　撤销只读设备后销毁其页面，其他设备仍能使用');
      return
    }
    await differentHost(p,config);
    assert.equal(await q.locator('#new').isVisible(),false);
    console.log('通过　Chromium 和 WebKit 独立配对、主屏幕粘贴邀请核对主机、只读权限与 Cookie');
    await p.locator('#new').click();
    await require('./remote-picker.cjs').chooseAgent(p,'mock');
    if(process.env.RCODE_TEST_PHOTOS){
      await require('./remote-photos.cjs')(p,q,shot);
      assert.deepEqual(errors,[]);
      return
    }
    const imageName='示例 图片(1).png';
    fs.copyFileSync(path.join(root,'remote/web/icon.png'),path.join(project,imageName));
    const projectDir=await p.evaluate(()=>project().path);
    const script='更新并重启 DEV(1).command';
    fs.writeFileSync(path.join(project,script),'#!/bin/sh\necho 脚本内容');
    await p.locator('#draft').fill('请生成示例文件 tools\n![示例](<'+projectDir+'/'+imageName+'>)\n[更新脚本](<'+projectDir+'/'+script+'#L2>)');
    await p.locator('#picker').first().setInputFiles([
      {name:'任务说明.md',mimeType:'text/plain',buffer:Buffer.from('第一条消息的附件')},
      {name:'手机截图.png',mimeType:'image/png',buffer:fs.readFileSync(path.join(root,'remote/web/icon.png'))}
    ]);
    await p.locator('#attachments button').filter({hasText:'任务说明.md'}).waitFor();
    await p.locator('#attachments button').filter({hasText:'手机截图.png'}).waitFor();
    await p.locator('#send:enabled').click();
    await visible(p,'#ask button');
    await q.locator('.entry').first().click();
    await visible(q,'#ask');
    assert.equal(await q.locator('#ask button').count(),0);
    await visible(p,'.work-title[aria-expanded=true]');
    await visible(p,'.work-group[aria-expanded=true]');
    await shot(p,'approval-dark');
    await shot(q,'approval-read-light');
    await click(p,'允许一次');
    await p.locator('.assistant').filter({hasText:'Done.'}).first().waitFor();
    await q.locator('.assistant').filter({hasText:'Done.'}).first().waitFor();
    for(const page of [p,q]){
      const turn=page.locator('.work-title');
      await page.locator('.work-title[aria-expanded=false]').waitFor();
      assert.equal(await page.locator('.message.tool:visible').count(),0);
      await turn.click();
      const group=page.locator('.work-group');
      assert.match(await group.innerText(),/读取了 3 个文件 · 运行了 2 条命令 · 编辑了 1 个文件/);
      await group.click();
      assert.equal(await page.locator('.message.tool:visible').count(),6);
      await page.locator('.work-step').filter({hasText:'git status'}).click();
      await visible(page,'.work-detail:not([hidden])');
      await shot(page,page===p?'work-dark':'work-light');
      await turn.click();
      await visible(page,'.assistant .tools');
      await page.locator('#messages .body .chat-file').filter({hasText:script}).click();
      assert.equal(await page.locator('#sheet .file-focus').textContent(),'echo 脚本内容');
      await click(page,'关闭');
      await page.locator('#messages .sent-file').filter({hasText:'任务说明.md'}).click();
      await page.locator('#sheet .chat-file-body').getByText('第一条消息的附件').waitFor();
      await click(page,'关闭');
      await page.locator('#messages .user .sent-images img').click();
      await page.locator('#sheet .photo-pane img').evaluate(img=>img.decode());
      await click(page,'关闭');
      await page.locator('#messages .chat-image img[alt="示例"]').click();
      await page.locator('#sheet .photo-pane img').evaluate(img=>img.decode());
      await click(page,'放大');
      await visible(page,'.photo-pane.zoomed');
      await click(page,'关闭')
    }
    assert(fs.existsSync(path.join(project,'mock-output.txt')));
    console.log('通过　新建会话、跨端审批、模拟模型写文件和流式结果');
    await q.locator('#more').click();await click(q,'文件');
    await q.locator('#workspace .entry').filter({hasText:'README.md'}).click();
    await q.getByText('手机文件预览').first().waitFor();
    await shot(q,'file-light');
    await click(q,'改动');
    await q.locator('#workspace .entry').filter({hasText:'README.md'}).click();
    await q.getByText('+手机文件预览').first().waitFor();
    await shot(q,'diff-light');
    await click(q,'返回对话');
    await shot(q,'chat-light');
    console.log('通过　WebKit 项目文件与 Git 差异');
    // 主机收完第二片后丢失回执，换网后应按主机已有的偏移继续。
    const offsets=[],uploads=new Set();
    await p.route('**/v1/uploads/*',async route=>{
      const request=route.request();
      if(request.method()==='PUT'){
        offsets.push(Number(request.headers()['upload-offset']));
        uploads.add(request.url());
        if(offsets.length===2){
          const stored=await route.fetch();
          assert.equal(stored.status(),200);
          await stored.dispose();
          return route.abort('connectionreset')
        }
      }
      return route.continue()
    });
    await p.locator('#picker').setInputFiles({name:'说明.txt',mimeType:'text/plain',buffer:Buffer.from('附件测试'.repeat(60000))});
    await p.locator('#attachments button').filter({hasText:'重试'}).waitFor();
    await p.context().setOffline(true);
    await visible(p,'#banner');
    await p.context().setOffline(false);
    await p.locator('#banner').waitFor({state:'hidden'});
    await p.locator('#draft').fill('quick 附件');
    await p.locator('#send').click();
    await p.getByText('Done quickly.',{exact:false}).first().waitFor();
    assert.equal(uploads.size,1);
    assert.deepEqual(offsets,Array.from({length:11},(_,i)=>i*65536));
    await p.unroute('**/v1/uploads/*');
    console.log('通过　丢失附件第二片回执，换网后从主机确认的第 131072 字节继续');
    await p.locator('#draft').fill('/side quick 旁支');
    await p.locator('#send').click();
    await visible(p,'#topic button');
    await p.locator('#back').click();
    await p.getByRole('button',{name:'从这条回复分叉'}).first().click();
    await visible(p,'#topic .source-link');
    assert(!await p.locator('#sheet').isVisible());
    await p.locator('#topic .source-link').click();
    await p.locator('#messages .targeted').waitFor();
    await require('./remote-picker.cjs').chooseAgent(p,'mock-claude','#model');
    await p.locator('#model[aria-label*="测试 claude"]').waitFor();
    console.log('通过　多分片上传、侧聊返回、按回复分叉和更换执行者');
    await p.locator('#more').click();await click(p,'终端');
    await click(p,'打开终端');
    await click(p,'接管输入');
    await visible(p,'#workspace .xterm');
    await p.getByRole('button',{name:'正在控制'}).waitFor();
    const term=p.locator('.xterm-helper-textarea');
    await term.focus();
    await p.keyboard.type('printf "test" > mobile-term.txt');
    await p.keyboard.press('Enter');
    await eventually(()=>fs.existsSync(path.join(project,'mobile-term.txt')));
    await shot(p,'terminal');
    await click(p,'返回对话');
    await p.locator('#back').click();
    await p.locator('#new').click();
    await require('./remote-picker.cjs').chooseAgent(p,'mock-claude');
    await p.locator('#draft').fill('child task: write the file');
    await p.locator('#send').click();
    await p.locator('#ask').getByRole('button',{name:'允许一次',exact:true}).waitFor();
    assert(!(await p.locator('#ask').innerText()).includes('core-'));
    await shot(p,'claude-approval');
    await click(p,'拒绝');
    await p.locator('.assistant').filter({hasText:'did not write'}).first().waitFor();
    await p.locator('#messages').getByText('审批结果 · 我的浏览器 · 拒绝',{exact:true}).waitFor();
    console.log('通过　模拟 Claude 的审批选项、拒绝结果和模型实际响应一致');
    await p.locator('#back').click();
    await p.locator('#new').click();
    await require('./remote-picker.cjs').chooseAgent(p,'mock-codex');
    await p.locator('#draft').fill('questions');
    await p.locator('#send').click();
    await p.locator('#ask input[type=radio]').first().check();
    await p.locator('#ask input[type=password]').fill('demo-answer');
    await click(p,'提交回答');
    await p.locator('.assistant').filter({hasText:'demo-answer'}).first().waitFor();
    await p.locator('#stop').waitFor({state:'hidden'});
    await p.locator('#draft').fill('steady');
    await p.locator('#send').click();
    await visible(p,'#stop');
    await p.locator('#draft').fill('change-in-turn');
    await p.locator('#send').click({delay:620});
    await p.locator('.assistant').filter({hasText:'first / change-in-turn'}).first().waitFor();
    await p.locator('#stop').waitFor({state:'hidden'});
    await p.locator('#draft').fill('steady');
    await p.locator('#send').click();
    await visible(p,'#stop');
    await p.locator('#draft').fill('steady 排队');
    await p.locator('#send').click();
    await p.getByText('已排队',{exact:true}).first().waitFor();
    await p.locator('.user').filter({hasText:'steady 排队'}).first().waitFor();
    await p.locator('#stop').click();
    await click(p,'确认停止');
    await p.locator('#stop').waitFor({state:'hidden'});
    await p.waitForFunction(()=>current().result===3);
    console.log('通过　模拟 Codex 提问、选项与输入、轮中插话、排队和定向停止');
    await p.locator('#draft').fill('未发送的中文草稿');
    await p.context().setOffline(true);
    await visible(p,'#banner');
    await p.context().setOffline(false);
    await p.locator('#banner').waitFor({state:'hidden'});
    assert.equal(await p.locator('#draft').inputValue(),'未发送的中文草稿');
    await p.setViewportSize({width:800,height:370});
    await shot(p,'rotate');
    await p.setViewportSize({width:320,height:610});
    await shot(p,'narrow');
    assert(await p.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
    console.log('通过　终端接管并输入、换网草稿、旋转和 320 像素窄屏');
    cli('mobile','read','--device',device);
    await p.getByRole('button',{name:'重新连接',exact:true}).first().click();
    await p.locator('#role').filter({hasText:'只读'}).waitFor();
    cli('mobile','revoke','--device',device);
    await p.getByText('从工作主机扫码加入').waitFor();
    assert.equal(await p.locator('#messages article').count(),0);
    console.log('通过　在线设备降权、撤销后清屏');
    assert.deepEqual(errors,[])
  }catch(e){
    for(const [name,page] of [['manager',manager],[swap?'webkit':'chromium',p],[swap?'chromium':'webkit',q]]){
      await shot(page,'failure-'+name).catch(()=>{});
      const text=await page.locator('body').innerText().catch(()=>'');
      console.error(name,text.replace(/\d{6}/g,'******').slice(-360))
    }
    throw e
  }
}
test().catch(e=>{console.error(String(e).replace(/#pair=[a-z0-9]+/g,'#pair=已隐藏'),e.stack?.split('\n').filter(s=>/remote-\w+\.cjs/.test(s)).join('\n'));process.exitCode=1})
.finally(async()=>{
  await Promise.all(browsers.map(b=>b.close().catch(()=>{})));
  bench?.stop();
  if(secondHost)try{secondHost('mobile','stop')}catch{}
  try{cli('mobile','stop')}catch{}
  for(const t of tasks)if(t.exitCode==null)t.kill();
  await delay(300);
  if(!process.env.RCODE_TEST_KEEP)fs.rmSync(dir,{recursive:true,force:true});
});
