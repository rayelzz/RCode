"""在隔离的 DEV 数据目录内实测后台、工具、分页、重启和附件权限。"""
import base64
import json
import os
from pathlib import Path
import re
import runpy
import sqlite3
import struct
import subprocess
import sys
import tempfile
import time
import urllib.request

def acp():
    # HTTP 客户端和仅能发送文字的客户端共用同一套发布、校验和存储。
    supported="--plain" not in sys.argv
    root=Path(os.environ["RCODE_DATA_DIR"])
    def send(**msg):
        print(json.dumps(dict(jsonrpc="2.0",**msg),ensure_ascii=False),flush=True)
    def update(**fields):
        send(method="session/update",params=dict(sessionId="visual",update=fields))
    def permission(server_name, call_id):
        # Cursor 的授权请求只有展示标题，真正的服务和工具在前一个更新事件里。
        update(sessionUpdate="tool_call",toolCallId=call_id,title="MCP: tool",kind="other",status="pending")
        update(sessionUpdate="tool_call_update",toolCallId=call_id,title="ycode: html_render",
               rawInput=dict(providerIdentifier=server_name,toolName="html_render",args=dict(html="<button>预览</button>")))
        update(sessionUpdate="tool_call_update",toolCallId=call_id,status="in_progress")
        call=dict(toolCallId=call_id,title="ycode-html_render: html_render",kind="other",status="pending")
        choices=[dict(optionId=kind,name=kind,kind=kind) for kind in ("allow_always","allow_once","reject_once")]
        send(id=call_id,method="session/request_permission",params=dict(sessionId="visual",toolCall=call,options=choices))
        reply=json.loads(next(sys.stdin))
        assert reply["id"]==call_id
        return reply["result"]["outcome"]["optionId"]
    def rpc(rid,method,**params):
        body=json.dumps(dict(jsonrpc="2.0",id=rid,method=method,params=params),ensure_ascii=False).encode()
        headers={x["name"]:x["value"] for x in server["headers"]}
        req=urllib.request.Request(server["url"],data=body,headers={**headers,"Content-Type":"application/json"})
        with urllib.request.urlopen(req,timeout=28) as r:
            return json.load(r)
    for line in sys.stdin:
        msg=json.loads(line)
        method=msg.get("method")
        if "id" not in msg:
            continue
        rid=msg["id"]
        if method=="initialize":
            send(id=rid,result=dict(protocolVersion=1,authMethods=[],agentCapabilities=dict(mcpCapabilities=dict(http=supported))))
        elif method=="session/new":
            servers=[x for x in msg["params"]["mcpServers"] if x["name"]=="ycode"]
            assert len(servers)==int(supported)
            if supported:
                server=servers[0]
            send(id=rid,result=dict(sessionId="visual",configOptions=[]))
        elif method=="session/prompt":
            prompt=next(b["text"] for b in msg["params"]["prompt"] if b["type"]=="text")
            marker=re.search(r'<rcode-visual id="[0-9a-f]{12}">',prompt)
            assert marker and "图标" in prompt
            start=marker.group()
            def chunk(text):
                update(sessionUpdate="agent_message_chunk",content=dict(type="text",text=text))
            if prompt.endswith("只要代码"):
                chunk("```html\n"+start+"<button>示例</button></rcode-visual>\n```")
                send(id=rid,result=dict(stopReason="end_turn"))
                continue
            if prompt.endswith("取消测试"):
                chunk(start+"<button>不应发布</button></rcode-visual>")
                send(id=rid,result=dict(stopReason="cancelled"))
                continue
            if prompt.endswith("同名工具"):
                assert permission("external","external-call")=="reject_once"
                send(id=rid,result=dict(stopReason="end_turn"))
                continue
            if prompt.endswith("预览失败"):
                update(sessionUpdate="tool_call",toolCallId="failed",title="ycode: html_preview",status="failed")
                chunk("改用文字说明。")
                send(id=rid,result=dict(stopReason="end_turn"))
                continue
            if supported:
                assert {x["name"] for x in rpc(1,"tools/list")["result"]["tools"]}=={"html_preview","html_render"}
                assert rpc(2,"tools/call",name="list_threads",arguments={})["result"]["isError"]
                assert "error" in rpc(3,"tools/call",name="list_threads",arguments={"text":"x"*1048577})
                text="文"*360000
                doc="<p>测试</p><!--"+text+"-->"
                args=dict(html=doc,height=111,title="同名页面")
                def render(n):
                    v=rpc(n,"tools/call",name="html_render",arguments=args)
                    return v["result"]["structuredContent"]["htmlRender"]["attachmentId"]
                assert permission("ycode","publish")=="allow_once"
                first=render(4)
                assert render(4)==first and render(5)!=first
                update(sessionUpdate="tool_call_update",toolCallId="publish",status="completed",rawOutput=dict(html=doc))
                chunk(start+"<button>已由工具发布</button></rcode-visual>")
            else:
                chunk(start[:5])
                chunk(start[5:]+'<style>body{min-height:50vh}</style><button onclick="this.textContent=42">切换方案</button></rcode-')
                chunk("visual>\n推荐 A。")
            (root/("acp-http" if supported else "acp-plain")).touch()
            send(id=rid,result=dict(stopReason="end_turn"))
        else:
            send(id=rid,result={})

def mock():
    # 模拟 Claude 的双向控制消息，专用工具不需要连接回主机网络。
    def send(**msg):
        print(json.dumps(msg, ensure_ascii=False), flush=True)
    def assistant(block):
        send(type="assistant", uuid=os.urandom(16).hex(), message=dict(role="assistant", content=[block]))
    def control(msg):
        req=msg["request"]
        payload={}
        if req["subtype"]=="initialize":
            assert "rcode" in req["sdkMcpServers"]
            payload=dict(models=[],current_permission_mode="default")
        send(type="control_response",response=dict(subtype="success",request_id=msg["request_id"],response=payload))
    for line in sys.stdin:
        msg=json.loads(line)
        if msg["type"]=="control_request":
            control(msg)
        if msg["type"]!="user":
            continue
        folder=Path(os.environ["RCODE_DATA_DIR"])
        doc=(folder/"sample.html").read_text()
        path=folder.parent/"project"/"original.html"
        full="--permission-mode=bypassPermissions" in sys.argv
        state={}
        def rpc(method,**params):
            rid=os.urandom(4).hex()
            rpc=dict(jsonrpc="2.0",id=rid,method=method,params=params)
            send(type="control_request",request_id=rid,request=dict(subtype="mcp_message",server_name="rcode",message=rpc))
            for line in sys.stdin:
                v=json.loads(line)
                if v["type"]=="control_request":
                    control(v)
                elif v["type"]=="control_response" and v["response"]["request_id"]==rid:
                    result=v["response"]["response"]["mcp_response"]
                    assert result["id"]==rid
                    return result["result"]
            raise RuntimeError("进程已中断")
        def unfinished(cancel):
            rid=os.urandom(4).hex()
            args=dict(title="不应进入历史",height=123,html="<div>取消测试</div>")
            msg=dict(jsonrpc="2.0",id=rid,method="tools/call",params=dict(name="html_render",arguments=args))
            send(type="control_request",request_id=rid,request=dict(subtype="mcp_message",server_name="rcode",message=msg))
            if cancel:
                send(type="control_cancel_request",request_id=rid)
        try:
            state["tools"]=[x["name"] for x in rpc("tools/list")["tools"]]
            assert "html_render" in rpc("initialize")["instructions"]
            def call(name,**args):
                return rpc("tools/call",name=name,arguments=args)
            for args in [dict(path=str(folder/"sample.html")),dict(html=doc,path="/bad"),dict(html='<div style="height:100vh"></div>'),dict(html='<img src="/tmp/test.png">')]:
                assert call("html_render",title="不应发布",height=300,**args)["isError"]
            if "list_threads" not in state["tools"]:
                assert call("list_threads")["isError"]
            if full:
                absent=folder.parent/"project"/"missing.png"
                test=call("html_preview",html=f'<img src="{absent}">',width=100,appearance="light")
                assert test["structuredContent"]["missingImages"]==[str(absent)]
                assert test["structuredContent"]["width"]==240
            if (folder/"edge").exists():
                unfinished(True)
                high='<div style="height:5010px">例</div><script>for(let i=0;i<36;i++)console.log("字".repeat(550))</script>'
                shot=call("html_preview",html=high,width=380)["structuredContent"]
                assert shot["contentHeight"]>5000 and shot["capturedHeight"]==4000
                assert len(shot["consoleMessages"])==20 and len(shot["consoleMessages"][0]["text"])==500
            for i,name in enumerate(["html_preview","html_render"]):
                args=dict(path=str(path)) if full else dict(html=doc)
                if i:
                    args.update(title="交互验证",height=state["contentHeight"])
                assistant(dict(type="tool_use",id=f"tool_{i}",name="mcp__rcode__"+name,input=args))
                result=call(name,**args)
                assert not result.get("isError"),result["content"][0]["text"]
                state.update(result["structuredContent"])
                if not i:
                    png=base64.b64decode(result["content"][1]["data"])
                    assert struct.unpack(">II",png[16:24])==(728,state["capturedHeight"])
                    (folder/"preview.png").write_bytes(png)
                send(type="user",message=dict(role="user",content=[dict(type="tool_result",tool_use_id=f"tool_{i}",content=result["content"])]))
            assistant(dict(type="text",text="交互验证完成。"))
            if (folder/"edge").exists():
                unfinished(False)
        except Exception as e:
            state["failure"]=str(e)[:300]
        (folder/"results.json").write_text(json.dumps(state,ensure_ascii=False))
        send(type="result",subtype="success",is_error=False,result="交互验证完成。",session_id="test-visual")

def check(folder):
    fx=runpy.run_path(str(Path(__file__).with_name("rcode-c99.py")))
    assert fx["identity"]["CFBundleIdentifier"]=="com.rayelzz.rcode.dev"
    data=folder/"data"
    project=folder/"project"
    data.mkdir()
    project.mkdir()
    html='<button id="click">原稿</button><script>console.log("脚本已执行");document.querySelector("button").onclick=()=>{const s=document.body.style;s.paddingBottom=s.paddingBottom?"":"236px"}</script>'
    if os.getenv("RCODE_VISUAL_SAMPLE"):
        html=Path(os.environ["RCODE_VISUAL_SAMPLE"]).read_text()
    usepath="--path" in sys.argv
    if usepath:
        if not html.lstrip().lower().startswith("<!doctype"):
            html="<!doctype html><html><body>"+html+"</body></html>"
        (project/"original.html").write_text(html)
    if "--edge" in sys.argv:
        (data/"edge").touch()
    (data/"sample.html").write_text(html)
    agents=[dict(id="page-agent",name="页面测试",driver="claude",command=sys.executable,args=["-I",str(Path(__file__).resolve()),"--mock"])]
    for name,args in [("acp-http",[]),("acp-plain",["--plain"])]:
        agents.append(dict(id=name,name=name,command=sys.executable,args=["-I",str(Path(__file__).resolve()),"--acp",*args]))
    (data/"agents.json").write_text(json.dumps(agents))
    env=dict(PATH=os.environ["PATH"],HOME=str(folder),RCODE_DATA_DIR=str(data),YCODE_NO_TRAY="1",SHELL="/bin/sh",
             YCODE_SELFTEST=str(project),USER=os.environ["USER"],LANG="en_US.UTF-8")
    resources=re.findall(r"RK_[A-Z_0-9]+",fx["header"].split("RK_NONE =",1)[1].split("}",1)[0])
    for first in (True,False):
        process=subprocess.Popen([fx["exe"],"--core"],env=env)
        try:
            fx["wait_until"](lambda:(data/"run/core.sock").exists())
            client=fx["Client"](data,"local",capabilities=1)
            client.sock.settimeout(35)
            if first:
                client.setting("agents.ycodeTools",False)
                client.send(str(project),kind="CMD_ADD_PROJECT")
                project_id=client.receive(kind="EV_PROJECT")[1][1]
                choices=json.dumps({"mode":"bypassPermissions"}) if usepath else None
                client.send("page-agent","设计一个可以直接在回复里操作的页面",None,choices,kind="CMD_NEW_THREAD",project=project_id)
                thread=client.receive(kind="EV_THREAD")[1][2]
                while True:
                    values,fields=client.receive(kind="EV_STATUS")
                    if fields[2]==thread and fields[6] in (0,3):
                        assert fields[6]==0,values
                        break
                result=json.loads((data/"results.json").read_text())
                assert "failure" not in result,result
                assert set(result["tools"])=={"html_preview","html_render"},result
                assert len(result["htmlRender"]["heights"])==9,result
                ref=result["htmlRender"]["attachmentId"]
                (data/"sample.html").write_text("原始文件已改变")
                if usepath:
                    (project/"original.html").unlink()
            with sqlite3.connect(f"file:{data}/state.sqlite?mode=ro",uri=True) as db:
                rows=db.execute("select seq,kind,title,text,input,output,detail from items where thread_id=? order by seq",(thread,)).fetchall()
            matches=[r for r in rows if r[4]==ref]
            assert len(matches)==1 and json.loads(matches[0][-1])==result["htmlRender"],rows
            assert "iVBOR" not in str(rows) and "<script" not in str(rows)
            seq=matches[0][0]
            assert any(r[0]>seq and r[1]==2 for r in rows)
            assert sum(r[1]==15 for r in rows)==1
            fx["wait_until"](lambda:len(list((data/"visuals"/str(thread)).glob("*.html")))==1)
            for key,n,attachment,expect in [("RK_PAGE",0,None,1),("RK_HTML",seq,ref,1),("RK_HTML",seq+1,ref,4),("RK_HTML",seq,"../state.sqlite",4)]:
                code=resources.index(key)+1
                client.send(attachment,kind="CMD_SUB",thread=thread,i1=code,i2=n)
                while True:
                    values,fields=client.receive(kind="EV_RES")
                    if fields[6:8]==(code,n):
                        break
                assert fields[8]==expect,(key,n,fields,values[:2])
                if key=="RK_PAGE":
                    assert ref in values[-1] and "<script" not in values[-1]
                if key=="RK_HTML" and expect==1:
                    assert html[-80:] in values[-1] and "原始文件已改变" not in values[-1]
            print("可视化回复验证通过", "首次发布" if first else "重启回看",result["htmlRender"]["heights"])
            old=fx["Client"](data,"legacy")
            old.send(kind="CMD_SUB",thread=thread,i1=resources.index("RK_PAGE")+1)
            while True:
                value,event=old.receive(kind="EV_RES")
                if event[6]==resources.index("RK_PAGE")+1:
                    assert "【可视化】交互验证" in value[-1] and ref not in value[-1]
                    break
            old.close()
            if not first:
                for name in ["acp-http","acp-plain"]:
                    client.send(name,"生成可视化页面",kind="CMD_NEW_THREAD",project=project_id)
                    while True:
                        values,fields=client.receive(kind="EV_THREAD")
                        if fields[2]>thread:
                            other=fields[2]
                            break
                    while True:
                        values,fields=client.receive(kind="EV_STATUS")
                        if fields[2]==other and fields[6] in (0,3):
                            assert fields[6]==0 and (data/name).exists(),(values,fields)
                            break
                    with sqlite3.connect(f"file:{data}/state.sqlite?mode=ro",uri=True) as db:
                        items=db.execute("select kind,input,text,output,detail from items where thread_id=? order by seq",(other,)).fetchall()
                    pages=[r[1] for r in items if r[0]==15]
                    assert len(pages)==(2 if name=="acp-http" else 1) and len(str(items))<3500
                    assert sum(r[0]==2 for r in items)==int(name=="acp-plain")
                    if pages:
                        sub=data/"visuals"/str(other)
                        fx["wait_until"](lambda:len(list(sub.glob("*.html")))==len(pages))
                        if name=="acp-http":
                            client.send("同名工具",kind="CMD_PROMPT",thread=other)
                            while True:
                                _,f=client.receive(kind="EV_SUMMARY")
                                if f[2]==other and f[6]==1:
                                    client.send("reject_once",kind="CMD_PERMISSION",thread=other,seq=f[3])
                                    break
                            while True:
                                _,f=client.receive(kind="EV_STATUS")
                                if f[2]==other and f[6] in (0,3):
                                    assert f[6]==0
                                    break
                        if name=="acp-plain":
                            html_page=(sub/(pages[0]+".html")).read_text()
                            assert "切换方案" in html_page and "min-height:50vw" in html_page
                            assert "script-src 'unsafe-inline'; img-src data:" in html_page
                            assert "切换方案" not in str(items) and items[-1][2]=="推荐 A。"
                            for question in ("只要代码","取消测试","预览失败"):
                                client.send(question,kind="CMD_PROMPT",thread=other)
                                while True:
                                    _,f=client.receive(kind="EV_STATUS")
                                    if f[2]==other and f[6] in (0,3):
                                        assert f[6]==0
                                        break
                            with sqlite3.connect(f"file:{data}/state.sqlite?mode=ro",uri=True) as db:
                                rows=db.execute("select kind,text from items where thread_id=?",(other,)).fetchall()
                                assert sum(kind==15 for kind,_ in rows)==1
                                assert any(kind==2 and "<button>示例" in text for kind,text in rows)
                                assert "不应发布" not in str(rows)
                                assert sum(kind==8 and "未发布交互页" in text for kind,text in rows)==1
                        client.send(ref,kind="CMD_SUB",thread=other,i1=resources.index("RK_HTML")+1,i2=seq)
                        while True:
                            _,f=client.receive(kind="EV_RES")
                            if f[2]==other and f[6]==resources.index("RK_HTML")+1:
                                assert f[8]==4
                                break
                        client.send(kind="CMD_REVERT",thread=other,i1=0,seq=3)
                        fx["wait_until"](lambda:not list(sub.glob("*.html")))
                    client.send(kind="CMD_DELETE_THREAD",thread=other)
                    client.receive(kind="EV_THREAD_GONE")
                    print("验证通过",name)
            client.send(kind="CMD_QUIT")
            process.wait(timeout=10)
            client.sock.close()
        finally:
            if process.poll() is None:
                process.terminate()
                process.wait(timeout=10)
    if "--ui" in sys.argv:
        env.update(YCODE_SELFTEST_VISUAL="all",YCODE_SHOT_DIR=str(folder),YCODE_LANG="zh-CN",
                   YCODE_DARK="1",YCODE_WINDOW=os.getenv("YCODE_WINDOW","1160x900"))
        run=subprocess.run([fx["exe"],"--open-thread="+str(thread)],env=env,capture_output=True,timeout=22)
        assert b"selftest: passed" in run.stderr,run.stderr.decode(errors="replace")[-1300:]
        for suffix in ["","-full","-zoom","-back","-wide","-fill","-top"]:
            assert (folder/("visual"+suffix+".png")).stat().st_size>5000
        print("验证通过 桌面内嵌、全屏、缩放、返回、主题和三档宽度")
        if not os.getenv("RCODE_VISUAL_SAMPLE"):
            env.update(YCODE_SELFTEST_VISUAL="tap",YCODE_WINDOW="900x700")
            run=subprocess.run([fx["exe"],"--open-thread="+str(thread)],env=env,capture_output=True,timeout=15)
            log=run.stderr.decode(errors="replace")
            heights=[int(x) for x in re.findall(r"内容高 (\d+)",log)]
            assert "selftest: passed" in log and len(heights)==3 and heights[0]<heights[1] and heights[2]==heights[0],log[-1080:]
            print("验证通过 窗口按钮点击后展开并缩回",heights)

if __name__=="__main__":
    if "--mock" in sys.argv:
        mock()
    elif "--acp" in sys.argv:
        acp()
    elif os.getenv("RCODE_VISUAL_DIR"):
        folder=Path(os.environ["RCODE_VISUAL_DIR"]).resolve()
        folder.mkdir()
        check(folder)
    else:
        with tempfile.TemporaryDirectory() as tmp:
            check(Path(tmp))
