'use strict';
// 用量只读。筛选条件保留在当前页面内，配对失效或设备权限变化时清空。
const usage={section:'stats',range:'week',group:'model',filters:{},colors:new Map()};
const countText=n=>{
  const unit=n>=1e9?'B':n>=1e6?'M':n>=1e3?'K':'';
  return (unit?Number((n/({B:1e9,M:1e6,K:1e3})[unit]).toFixed(1)):n||0)+unit
};
const tokens=x=>(x?.in||0)+(x?.out||0)+(x?.cr||0)+(x?.cw||0);
const costText=x=>x?.req&&!x?.cost_n?'暂无价格':'$'+(x?.cost||0).toFixed(2);
const clockText=at=>new Date(at).toLocaleTimeString('zh-CN',{hour:'2-digit',minute:'2-digit',hour12:false});
const windowPercent=w=>Number.isFinite(w.used_pct)&&w.used_pct>=0?w.used_pct:Number.isFinite(w.used)&&w.limit>0?w.used*100/w.limit:-1;
function windowName(w){
  const [key,...tail]=(w.name||'quota').split(' ');
  const name=({'5h':'5 小时',weekly:'每周','7d':'每周',week:'每周',day:'每天',month:'每月',primary:'主要额度',secondary:'次要额度',quota:'额度',limit:'限额'})[key]||key;
  return [name,...tail].join(' ')
}
const usageGroups=[['model','模型'],['src','来源'],['provider','供应商'],['project','项目']];
const usageRanges=[['day','日'],['week','周'],['month','月'],['year','年']];
const balanceText=b=>({USD:'$',CNY:'¥',EUR:'€'}[b.currency]||b.currency+' ')+Number(b.amount).toFixed(2);
function clearUsage(){
  S.quotas.clear();usage.colors.clear();
  Object.assign(usage,{stats:null,rank:null,heat:null,filters:{},range:'week',group:'model',section:'stats',updated:0});
  S.usageBack=null
}
function loadQuotas(refresh=false){
  if(!connected())return;
  for(const a of S.agents.filter(a=>a.available).slice(0,64)){
    if(refresh||!S.quotas.has(a.id)||S.quotas.get(a.id).socket!==S.connectNo)
      write({op:'quota',agent:a.id,intent:refresh?'refresh':''})
  }
}
function accountSummary(node,id){
  node.disabled=id==='*';
  if(id==='*'){node.replaceChildren(span('跨 Agent 的常用模型，点一下就换过去'));return}
  const q=S.quotas.get(id);
  node.replaceChildren(span(q?.plan||agentName(id)));
  const windows=q?.windows?.filter(w=>windowPercent(w)>=0)||[];
  if(windows.length){
    for(const w of windows.slice(0,2)){
      const n=windowPercent(w);
      node.append(el('small',n>=80?'warn':'',(n>=80?'⚠ ':'')+windowName(w)+' '+Math.round(n)+'%'))
    }
  }else if(q?.balance?.length)node.append(el('small','',balanceText(q.balance[0])));
  else node.append(el('small','',q?.asking?'正在查询…':q?.waiting?'待上报':q?.source==='api'?'API 账号':'额度详情'));
  node.append(icon('next'))
}
function openQuota(agent){
  const back={thread:S.current,project:S.create?.project,fixed:S.fixedProject};
  openUsage('quota',back);
  const row=[...document.querySelectorAll('.quota')].find(n=>n.dataset.profile===agent);
  row?.scrollIntoView({block:'center'})
}
function returnFromUsage(){
  const back=S.usageBack;
  if(back?.thread&&S.threads.has(back.thread))openChat(back.thread);
  else if(back?.project){S.fixedProject=back.fixed;createThread(back.project,true);textBox.focus({preventScroll:true})}
  else home()
}
function endUsage(){
  if(connected())write({op:'usage',intent:'close'});
  usage.stats=usage.rank=usage.heat=null;usage.error=false
}
function requestUsage(refresh=false){
  if(!connected())return;
  const {range,group,filters}=usage;
  write({op:'usage',intent:refresh?'refresh':'',usage:{range,group,...filters}})
}
function usageEvent(v){
  if(v.op==='quota'){
    if(!S.agents.some(a=>a.id===v.agent&&a.available))return;
    const old=S.quotas.get(v.agent);
    const data=v.failed?{...old,stale:true,error:{kind:'transient'}}:v.data;
    S.quotas.set(v.agent,{...data,socket:S.connectNo});
    if(activeOptions?.account&&activeOptions.filter===v.agent)accountSummary(activeOptions.account,v.agent);
    badges();
    if(S.route==='usage'&&usage.section==='quota')renderUsage();
    return
  }
  if(S.route!=='usage'||usage.section!=='stats')return;
  if(v.part==='choices'){
    const list=$('#usage-'+v.group);
    if(list)list.replaceChildren(...v.choices.map(x=>option(x.name,x.key)));
    return
  }
  if(v.failed){usage.error=true;renderUsage();return}
  usage[v.part]=v.data;
  usage.updated=Date.now();renderUsage()
}
function openUsage(section='stats',back=null){
  if(S.route!=='usage')leavePage(!!back?.project);
  else endUsage();
  S.usageBack=back;
  usage.section=section;usage.expanded=false;usage.error=false;
  panel('usage');
  const container=$('#usage'),content=el('div','usage-body scroll');
  const updated=el('small','updated');
  const head=el('header','page-head',back?actionIcon('回到对话','back',returnFromUsage,'glass'):null,el('h1','','用量'),updated,
    actionIcon('刷新用量','refresh',refreshUsage,'glass'));
  const tabs=segment([['stats','统计'],['quota','额度']],section,key=>openUsage(key,S.usageBack),'用量');
  container.replaceChildren(head,tabs,content);
  shrinkOnScroll(content);pullRefresh(content,refreshUsage);
  if(section==='stats')requestUsage();else loadQuotas();
  renderUsage()
}
function refreshUsage(){
  if(!connected()){notify('请等待重新连接');return}
  usage.error=false;
  if(usage.section==='quota')loadQuotas(true);
  else requestUsage(true);
  notify('正在更新用量…')
}
function changeUsage(filters,range,group=usage.group){
  const changed=['model','source','provider','project'].some(k=>filters[k]!==usage.filters[k]);
  const period=range!==usage.range||['from','to'].some(k=>filters[k]!==usage.filters[k]);
  if(!changed&&!period&&group===usage.group)return;
  if(changed||period)usage.stats=null;
  if(changed)usage.heat=null;
  Object.assign(usage,{filters,range,group,expanded:false,rank:null,error:false});
  requestUsage();renderUsage()
}
function filterUsage(){
  const filters={...usage.filters};
  const fields=[];
  const dateInput=value=>Object.assign(input(''),{type:'date',value:value?dateValue(value):''});
  const from=dateInput(filters.from),to=dateInput(filters.to?filters.to-1:0);
  function dateValue(seconds){
    const d=new Date(seconds*1000);
    return [d.getFullYear(),String(d.getMonth()+1).padStart(2,'0'),String(d.getDate()).padStart(2,'0')].join('-')
  }
  for(const [key,label] of usageGroups){
    const name=key==='src'?'source':key;
    if(key==='project'){
      const select=el('select','',option('全部项目',''),...[...S.projects.values()].map(x=>option(x.title,x.path)));
      select.value=filters.project||'';
      select.onchange=()=>{if(select.value)filters.project=select.value;else delete filters.project};
      fields.push(field(label,select));continue
    }
    const selection=input('全部'+label,filters[name]||'');
    const rank=key==='model'?usage.stats?.rank:key===usage.group?usage.rank?.rank:null;
    const list=el('datalist','',...(rank||[]).filter(x=>x.key).map(x=>option(x.name,x.key)));
    list.id='usage-'+key;selection.setAttribute('list',list.id);
    selection.onfocus=()=>{
      const {from,to}=usage.filters;
      write({op:'usage',intent:'choices',usage:{range:usage.range,group:key,from,to}})
    };
    selection.oninput=()=>{if(selection.value.trim())filters[name]=selection.value.trim();else delete filters[name]};
    fields.push(field(label,selection),list)
  }
  function apply(){
    let range=usage.range;
    if(from.value||to.value){
      const start=new Date(from.value+'T00:00:00'),end=new Date(to.value+'T00:00:00');
      end.setDate(end.getDate()+1);
      if(!from.value||!to.value||!(end>start)||+start<=0||+end>4102444800000||end-start>3660*864e5){notify('请检查日期，范围最长十年');return}
      filters.from=+start/1000;filters.to=+end/1000;range='custom'
    }else{delete filters.from;delete filters.to;if(range==='custom')range='week'}
    if(Object.values(filters).some(x=>/[;\r\n]/.test(String(x))||new TextEncoder().encode(String(x)).length>768)){notify('筛选值过长或包含分号');return}
    closeSheet();changeUsage(filters,range)
  }
  sheet('筛选用量',row(field('开始日期',from),field('结束日期',to)),...fields,
    row(button('清除筛选',()=>{closeSheet();changeUsage({},usage.range==='custom'?'week':usage.range)},'bare'),grow(),button('应用',apply,'primary')))
}
function renderUsage(){
  const box=$('#usage .usage-body');
  if(!box)return;
  const top=box.scrollTop,offset=box.querySelector('.heat')?.scrollLeft;
  box.replaceChildren();
  if(usage.section==='quota'){
    const profiles=S.agents.filter(a=>a.available);
    $('#usage .updated').textContent='账号额度';
    for(const a of profiles)box.append(quotaCard(a,S.quotas.get(a.id)));
    if(!profiles.length)box.append(blank('主机暂无可用账号'));
    box.scrollTop=top;return
  }
  $('#usage .updated').textContent=usage.updated?clockText(usage.updated)+' 更新':'';
  const count=Object.keys(usage.filters).length-(usage.range==='custom'?1:0);
  const ranges=segment(usageRanges,usage.range,key=>{
    const {from,to,...filters}=usage.filters;
    changeUsage(filters,key)
  },'统计范围');
  box.append(el('div','range-row',ranges,button('筛选'+(count?' · '+count:''),filterUsage,'chip','sort')));
  if(usage.error)box.append(button('读取统计失败，重新加载',refreshUsage,'bare full'));
  const d=usage.stats;
  if(!d){if(!usage.error)box.append(el('div','tiles skeleton',...Array.from({length:4},()=>el('div','tile'))));return}
  if(usage.range==='custom')box.append(p(dateLabel(d.from)+' — '+dateLabel(d.to-1)));
  if(d.index?.state){
    const mb=n=>(n/1048576).toFixed(1)+' MB';
    box.append(p(d.index.total?'正在建立统计 · '+mb(d.index.done)+' / '+mb(d.index.total):'正在检查主机上的用量记录…'))
  }
  const total=tokens(d.totals),prev=tokens(d.prev);
  function tile(name,number,extra){return el('div','tile',el('small','',name),el('b','',number),extra)}
  const delta=prev?Math.round((total-prev)/prev*100):0;
  const cost=tile('费用',costText(d.totals),el('small','', '按 API 价折算'));cost.classList.add('wide');
  box.append(el('div','tiles',tile('总量',countText(total),prev?el('span','delta',(delta>0?'↑':delta<0?'↓':'')+Math.abs(delta)+'%'):null),
    tile('缓存命中',(100*d.totals.hit).toFixed(1)+'%'),tile('输入',countText(d.totals.in)),tile('输出',countText(d.totals.out)),cost));
  if(d.totals.cost_n<d.totals.req)box.append(p('部分请求没有价格'));
  if(d.totals.req)box.append(chart(d));
  else box.append(el('p','empty-usage',d.index?.state?'正在读取本期用量':'所选范围内暂无用量记录'));
  if(usage.heat){
    const heat=heatMap(usage.heat);box.append(heat);
    const scroller=heat.querySelector('.heat');scroller.scrollLeft=offset??scroller.scrollWidth
  }
  box.append(rankList(usage.group==='model'?d:usage.rank,total));
  box.scrollTop=top
}
const dateLabel=(at,options={month:'numeric',day:'numeric'})=>new Date(at*1000).toLocaleDateString('zh-CN',options);
function modelColors(groups){
  const top=groups.slice(0,3),pool=[1,2,3];
  for(const g of top){
    const old=usage.colors.get(g.key);
    if(old)pool.splice(pool.indexOf(old),1)
  }
  const colors=new Map(top.map(g=>[g.key,usage.colors.get(g.key)||pool.shift()]));
  usage.colors=colors;
  return colors
}
function swatch(index){
  const i=el('i','swatch');i.style.background='var(--s'+index+')';return i
}
function chart(d){
  const colors=modelColors(d.groups),groups=d.groups.slice(0,3);
  if(d.groups.length>3)groups.push({name:'其他'});
  const legend=el('div','legend');
  const data=d.series.map(x=>({t:x.t,values:groups.map((g,i)=>i===3?x.v.slice(3).reduce((a,b)=>a+b,0):x.v[i]),
    total:x.v.reduce((a,b)=>a+b,0)}));
  const sums=groups.map((g,i)=>data.reduce((n,b)=>n+b.values[i],0));
  groups.forEach((g,i)=>legend.append(el('span','',swatch(colors.get(g.key)||4),g.name||'未知模型',' · '+countText(sums[i]))));
  const max=Math.max(1,...data.map(x=>x.total));
  const graph=el('div','stacked-bars');
  graph.style.minWidth=Math.max(0,data.length*10)+'px';
  const every=Math.max(1,Math.ceil(data.length/7));
  const time=at=>d.bucket==='hour'?clockText(at).slice(0,2)+' 时':dateLabel(at);
  const info=el('p','bar-details','点柱子看明细');info.setAttribute('aria-live','polite');
  for(const [i,b] of data.entries()){
    const detail=[time(b.t)+' · '+b.total.toLocaleString(),...b.values.map((v,j)=>(groups[j].name||'未知模型')+' '+countText(v))].join('  ');
    const btn=button('',()=>{info.textContent=detail},'bar');
    btn.setAttribute('aria-label',detail);
    for(const [j,val] of b.values.entries()){
      const block=swatch(colors.get(groups[j].key)||4);
      block.style.height=(val/max*100)+'%';btn.append(block)
    }
    if(i%every===0)btn.append(el('small','',time(b.t)));
    graph.append(btn)
  }
  return el('section','usage-card',row(title(({hour:'每小时',day:'每天',week:'每周',month:'每月'})[d.bucket]),grow(),p('峰值 '+countText(max))),
    legend,el('div','chart-scroll',graph),info)
}
function heatMap(d){
  const grid=el('div','heat-grid'),note=el('small','','共 '+countText(d.total));
  const start=new Date(d.from*1000);
  const leading=(start.getDay()+6)%7;
  for(let i=0;i<leading;i++)grid.append(el('i'));
  d.days.forEach((v,i)=>{
    const date=new Date(start);date.setDate(start.getDate()+i);
    const n=v===0?0:1+d.q.slice(0,3).filter(level=>v>level).length;
    const label=dateLabel(+date/1000)+' · '+v.toLocaleString()+' tokens';
    const b=button('',()=>{note.textContent=label},'heat-cell');
    b.setAttribute('aria-label',label);b.title=label;
    b.style.background='var(--h'+n+')';grid.append(b)
  });
  const key=el('div','heat-key','少',...[0,1,2,3,4].map(n=>Object.assign(el('i'),{style:'background:var(--h'+n+')'})),'多');
  return el('section','usage-card',row(title('近半年'),grow(),note),el('div','heat',grid),key)
}
function meter(value,color){
  const bar=el('i');bar.style.width=Math.min(100,Math.max(0,value))+'%';bar.style.background=color;
  return el('div','meter',bar)
}
function rankList(d,total){
  const tabs=segment(usageGroups,usage.group,key=>changeUsage(usage.filters,usage.range,key),'排行维度');
  const list=el('section','usage-card rank-list',title('排行'),tabs);
  if(!d||d.group!==usage.group)return list;
  const entries=d.rank||[];
  for(const item of entries.slice(0,usage.expanded?entries.length:20)){
    const n=tokens(item),pct=total?n/total*100:0;
    const color=usage.group==='model'?usage.colors.get(item.key)||4:4;
    const number=el('div','rank-number',countText(n)+' · '+pct.toFixed(1)+'%',el('small','',costText(item)));
    list.append(row(swatch(color),grow(span(item.name||'未标注'),meter(pct,'var(--s'+color+')')),number))
  }
  if(!entries.length)list.append(p('暂无排行'));
  if(entries.length>20)list.append(button(usage.expanded?'收起':'全部 '+entries.length+' 项',()=>{usage.expanded=!usage.expanded;renderUsage()},'bare full'));
  if(d.more)list.append(p('主机另有 '+d.more+' 项未返回'));
  return list
}
function resetText(seconds){
  const delta=Math.ceil((seconds-Date.now()/1000)/60);
  if(delta<=0)return '已到重置时间，等待更新';
  if(delta>=14*1440)return dateLabel(seconds,{year:'numeric',month:'long',day:'numeric'})+' 重置';
  const left=delta>=1440?Math.floor(delta/1440)+' 天 '+Math.floor(delta%1440/60)+' 小时':(delta>=60?Math.floor(delta/60)+' 小时 ':'')+(delta%60)+' 分';
  return left.replace(/ 0 (小时|分)$/,'')+'后重置（'+(delta>=1440?dateLabel(seconds)+' ':'')+clockText(seconds*1000)+'）'
}
function quotaCard(a,q){
  const card=el('section','quota',row(providerMark(a.id),grow(span(a.name)),el('small','',q?.at?clockText(q.at*1000)+' 更新':'')));
  card.dataset.profile=a.id;
  if(!q||q.asking&&!q.windows?.length&&!q.balance?.length){card.append(p('正在读取额度…'));return card}
  if(q.plan)card.append(p(q.plan));
  const errors={auth:'需在主机重新登录',need_cred:'需在主机补充凭据',shape:'供应商返回的格式已变化',unsupported:'这个套餐不提供查询接口',transient:'暂时无法更新额度'};
  if(q.error||q.stale)card.append(el('p','warn',(q.stale?'已过期 · ':'')+(errors[q.error?.kind]||'暂时无法更新额度')));
  for(const w of q.windows||[]){
    const n=windowPercent(w),critical=n>=100,warn=n>=80;
    const label=n>=0?Math.round(n)+'%':'';
    card.append(el('div','quota-line',span(windowName(w)),meter(n,critical?'var(--red)':warn?'#fbb315':'var(--sub)'),el('b','',label)));
    if(Number.isFinite(w.used)&&w.used>=0&&w.limit>0&&w.unit!=='percent'){
      const amount=value=>['CNY','USD','EUR'].includes(w.unit)?balanceText({amount:value,currency:w.unit}):value;
      card.append(p(amount(w.used)+' / '+amount(w.limit)+(['requests','times'].includes(w.unit)?' 次':'')))
    }
    if(warn)card.append(el('strong',critical?'danger':'warn',critical?'⚠ 已用完':'⚠ 接近上限'));
    if(w.resets)card.append(p(resetText(w.resets)))
  }
  for(const b of q.balance||[])card.append(row(grow('余额'),el('strong','',balanceText(b))));
  if(!q.windows?.length&&!q.balance?.length&&!q.error)card.append(p(q.waiting?'等待模型上报额度':'这个套餐不提供查询接口'));
  if(a.console&&!q.windows?.length&&!q.balance?.length&&!q.waiting){
    card.append(Object.assign(el('a','blue','打开控制台'),{href:a.console,target:'_blank',rel:'noopener noreferrer'}))
  }
  return card
}
