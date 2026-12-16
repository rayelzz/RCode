'use strict';
// 仅构造受支持的文本节点。模型给出的 HTML 不会在工作台上下文执行。
async function copyText(text){
  try{await navigator.clipboard.writeText(text);notify('已复制');return true}
  catch{
    const field=Object.assign(el('textarea'),{readOnly:true,rows:5,value:text});
    sheet('请选择并复制',field);field.select()
  }
}
function excerpt(text){
  return text.replace(/\x60{3}[\w-]*(?:\r?\n)?/g,' ').replace(/\x60+|\*\*|~~/g,'').replace(/\s+/g,' ').trim()
}
// 链接目标可以带空格、转义和成对括号。未写完的流式链接暂时保留原文。
function linkTarget(text,start){
  let depth=1,angle=text[start]==='<';
  for(let i=start;i<text.length;i++){
    const ch=text[i];
    if(ch==='\\'){i++;continue}
    if(angle){if(ch==='>')angle=false;continue}
    if(ch==='(')depth++;
    if(ch===')'&&--depth===0){
      const source=text.slice(start,i).trim().replace(/\s+["'][^"']*["']$/,'').replace(/^<(.*)>$/,'$1');
      return {source,end:i+1}
    }
  }
}
function inlineText(node,text,owner,base){
  const pieces=/\x60[^\x60\n]+\x60|\*\*[^*\n]+\*\*|~~[^~\n]+~~|(!?)\[([^\]\n]*)\]\(/g;
  let at=0,match;
  while((match=pieces.exec(text))){
    const [piece,image,label]=match;
    if(at<match.index)node.append(text.slice(at,match.index));
    if(label!==undefined){
      const target=linkTarget(text,pieces.lastIndex);
      if(!target){node.append(text.slice(match.index));return node}
      const {source,end}=target;
      pieces.lastIndex=end;
      if(image)node.append(markdownImage(label,source,owner,base));
      else if(/^(?:https?:\/\/|mailto:)/i.test(source))node.append(Object.assign(el('a','',label||source),{href:source,target:'_blank',rel:'noopener noreferrer'}));
      else node.append(markdownFile(label,source,base))
    }else if(piece.startsWith('\x60')){
      const value=piece.slice(1,-1);
      node.append(markdownFile(value,value,base,true)||el('code','',value))
    }else node.append(inlineText(el(piece.startsWith('**')?'strong':'s'),piece.slice(2,-2),owner,base));
    at=pieces.lastIndex
  }
  if(at<text.length)node.append(text.slice(at));
  return node
}
function codeBlock(lang,code){
  const copy=actionIcon('复制代码','copy',()=>copyText(code));
  return el('div','code-block',el('div','code-head',span(lang||'代码'),copy),el('pre','',el('code','',code)))
}
function renderBody(text,owner={},base=''){
  if(!prefs.markdown)return el('div','body',String(text||''));
  return renderMarkdown(text,owner,base)
}
function renderMarkdown(text,owner={},base=''){
  const box=el('div','body');text=String(text||'');
  const inline=(node,value)=>inlineText(node,value,owner,base);
  const lines=text.replaceAll('\r\n','\n').split('\n');
  const cells=line=>line.trim().replace(/^\||\|$/g,'').split('|').map(x=>x.trim());
  let list;
  for(let i=0;i<lines.length;i++){
    const line=lines[i];
    const start=line.match(/^\s*(\x60{3,}|~{3,})\s*([^\s]*)/);
    const bullet=line.match(/^\s*([-*+]|\d+[.)])\s+(.+)/);
    const heading=line.match(/^(#{1,6})\s+(.+)/);
    if(!bullet)list=null;
    if(start){
      const chunk=[];
      while(++i<lines.length&&!lines[i].trimStart().startsWith(start[1]))chunk.push(lines[i]);
      box.append(codeBlock(start[2],chunk.join('\n')))
    }else if(line.includes('|')&&lines[i+1]?.includes('|')&&cells(lines[i+1]).every(x=>/^:?-{2,}:?$/.test(x))){
      const table=el('table');
      const add=(type,row)=>table.append(el('tr','',...cells(row).map(x=>inline(el(type),x))));
      add('th',line);i++;
      while(i+1<lines.length&&lines[i+1].includes('|'))add('td',lines[++i]);
      box.append(el('div','table-scroll',table))
    }else if(heading)box.append(inline(el('h'+Math.min(heading[1].length+1,5)),heading[2]));
    else if(bullet){
      const tag=/^\d/.test(bullet[1])?'ol':'ul';
      if(!list||list.localName!==tag){list=el(tag);if(tag==='ol')list.start=parseInt(bullet[1],10);box.append(list)}
      list.append(inline(el('li'),bullet[2].replace(/^\[x\] /i,'✓ ').replace(/^\[ \] /,'◻ ')))
    }else if(/^>/.test(line))box.append(inline(el('blockquote'),line.replace(/^> ?/,'')));
    else if(/^(-{3,}|\*{3,})$/.test(line))box.append(el('hr'));
    else if(!line.trim())box.append(el('div','line-gap'));
    else box.append(inline(el('div','prose'),line))
  }
  return box
}
