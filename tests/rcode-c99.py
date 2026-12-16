"""用真实常驻后台、独立客户端与本机协议服务验证迁移。测试不读取用户的账号和资料。"""
from pathlib import Path
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import base64
import os
import plistlib
import re
import shutil
import socket
import sqlite3
import struct
import subprocess
import sys
import tempfile
import threading
import time

root = Path(__file__).resolve().parents[1]
app = Path(sys.argv[1]) if len(sys.argv) > 1 and not sys.argv[1].startswith("--") else root / "build-dev/RCode DEV.app"
identity = plistlib.loads((app / "Contents/Info.plist").read_bytes())
exe = app / "Contents/MacOS" / identity["CFBundleExecutable"]
assert exe.exists() and not (exe.parents[1] / "Helpers/RCodeTools.app").exists()
assert b"libswift" not in subprocess.check_output(["otool", "-L", exe])
header = re.sub(r"/\*.*?\*/", "", (root / "src/proto/msg.h").read_text(), flags=re.S)
ids = {}
for prefix, first in [("EV", 0), ("CMD", 100)]:
    body = header.split(prefix + "_NONE =", 1)[1].split("}", 1)[0]
    ids.update({key: i for i, key in enumerate(re.findall(prefix + r"_[A-Z_0-9]+", body), first + 1)})
format = "<IqqiQQiii"
size = struct.calcsize(format)


class Client:
    def __init__(self, directory, name, capabilities=0):
        self.capabilities=capabilities
        self.panel = name.startswith("tool:")
        self.sock = socket.socket(socket.AF_UNIX)
        self.sock.settimeout(6)
        self.sock.connect(str(directory / "run/core.sock"))
        self.send((directory / "run/core.token").read_text().strip(), name, kind="CMD_HELLO", i1=1)
        self.receive(kind="EV_HELLO")
        if self.panel:
            self.prefs=self.receive("prefs")

    def send(self, *strings, kind="CMD_TOOLBOX", seq=0, ver=0, i1=0, i2=0, i3=0, project=0, thread=0):
        msg = struct.pack(format, ids[kind], project, thread, seq, ver, self.capabilities if kind=="CMD_HELLO" else 0, i1, i2, i3)
        for s in list(strings) + [None] * (5 - len(strings)):
            if s is None:
                msg += struct.pack("<I", 0xffffffff)
            else:
                raw = s if isinstance(s,bytes) else s.encode()
                msg += struct.pack("<I", len(raw)) + raw
        self.sock.sendall(struct.pack("<I", len(msg)) + msg)

    def read(self, n):
        chunks = bytearray()
        while len(chunks) < n:
            part = self.sock.recv(n - len(chunks))
            assert part, "连接意外结束"
            chunks.extend(part)
        return bytes(chunks)

    def receive(self, op=None, kind="EV_TOOLBOX"):
        while True:
            payload = self.read(struct.unpack("<I", self.read(4))[0])
            fields = struct.unpack_from(format, payload)
            pos = size
            values = []
            for _ in range(5):
                n = struct.unpack_from("<I", payload, pos)[0]
                pos += 4
                if n == 0xffffffff:
                    values.append(None)
                else:
                    values.append(payload[pos:pos+n].decode(errors="replace"))
                    pos += n
            if self.panel:
                assert fields[0] in [ids[i] for i in ("EV_TOOLBOX","EV_HELLO","EV_BYE","EV_PONG")], fields
                assert b"fixture-secret" not in payload and b"private-window" not in payload
            if fields[0] != ids[kind]:
                continue
            if op and values[0] != op:
                if values[0] in ("status", "prefs"):
                    continue
                raise AssertionError((op, values[:2]))
            return values, fields

    def agents(self):
        resources = re.findall(r"RK_[A-Z_0-9]+", header.split("RK_NONE =", 1)[1].split("}", 1)[0])
        code = resources.index("RK_AGENTS") + 1
        self.send(kind="CMD_SUB", i1=code, i3=0x100)  # RES_FRESH，检查当前后台实际找到的命令
        while True:
            values, fields = self.receive(kind="EV_RES")
            if fields[6] == code:
                if fields[8] != 1:
                    raise RuntimeError("读取供应商列表失败")
                return {a["id"]: a for a in json.loads(values[-1])}

    def setting(self, key, value):
        self.send(key, json.dumps(value), kind="CMD_SETTINGS_SET")
        self.receive(kind="EV_SETTINGS")

    def close(self):
        self.send(kind="CMD_BYE")
        self.sock.close()


class LocalModel(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        self.send_error(404)

    def do_POST(self):
        raw=self.rfile.read(int(self.headers["Content-Length"]))
        if self.path.endswith("/audio/transcriptions"):
            assert self.path=="/voice/v1/audio/transcriptions"
            assert self.headers["Authorization"]=="Bearer fixture-secret"
            assert b'name="file"' in raw and b"RIFF" in raw and b"voice-fixture" in raw
            self.server.audio+=1
            self.send_response(200)
            self.end_headers()
            self.wfile.write(json.dumps({"text":"测试转写"}).encode())
            return
        data = json.loads(raw)
        if self.path=="/audio/v1/chat/completions":
            assert data["model"]=="chat-audio" and self.headers["Authorization"]=="Bearer fixture-secret"
            audio=data["messages"][1]["content"][0]["input_audio"]
            assert audio["format"]=="wav" and base64.b64decode(audio["data"]).startswith(b"RIFF")
            self.send_response(200)
            self.end_headers()
            self.wfile.write(json.dumps({"choices":[{"message":{"content":"多模态识别"}}]}).encode())
            return
        value = data["messages"][-1]["content"]
        if value=="会议安排": assert "按要点分行" in data["messages"][0]["content"]
        self.server.calls.append((self.path, data["model"], self.headers["Authorization"], value))
        if value.startswith("slow"):
            time.sleep(0.5)
        self.send_response(200)
        self.end_headers()
        try:
            self.wfile.write(json.dumps({"choices": [{"message": {"content": "译文 " + value}}]}).encode())
        except (BrokenPipeError, ConnectionResetError):
            pass


def wait_until(check):
    for _ in range(150):
        if check():
            return
        time.sleep(.04)
    raise AssertionError("等待超时")


def exercise(path, server):
    work = Client(path, "local")
    # 改变录屏偏好后重连，确认四项独立生效，且没有使语音请求版本失效。
    recorder = Client(path, "tool:record")
    version = recorder.prefs[1][4]
    for option, value in (("gif", 1), ("mic", 1), ("audio", 1), ("cursor", 0)):
        recorder.send("recordOption", option, i1=value)
        work.receive(kind="EV_SETTINGS")
    recorder.close()
    recorder = Client(path, "tool:record")
    saved = json.loads(recorder.prefs[0][1])
    assert recorder.prefs[1][4] == version
    assert saved["toolbox.recordFormat"] == "gif" and saved["toolbox.recordMic"] and saved["toolbox.recordAudio"]
    assert not saved["toolbox.recordCursor"]
    recorder.close()
    print("录屏偏好跨窗口保留，语音版本不变")
    work.setting("toolbox.translateAgent", "translate1")
    work.setting("toolbox.translateModel", "fixture")
    work.setting("toolbox.agent", "default1")
    panel = Client(path, "tool:translate")
    work.setting("private-window", "private-window")
    work.setting("toolbox.selection",False)
    work.send("selected","disabled")
    work.setting("toolbox.selection",True)
    work.send("selected", "hello","local.rcode-test.target",i1=-250,i2=800,i3=421)
    content,fields=panel.receive("show")
    assert content[1:4]==["selected","hello","local.rcode-test.target"] and fields[6:9]==(-250,800,421)
    assert not server.calls
    print("自动划词开关、跨屏鼠标落点、选中后零模型请求通过")
    work.close()
    panel.send("process", "hello", "translate", seq=1)
    data, f = panel.receive("result")
    assert f[3] == 1 and data[1] == "译文 hello"
    assert server.calls == [("/translate/v1/chat/completions", "fixture", "Bearer fixture-secret", "hello")], server.calls
    panel.send("draft", "hello\n\n译文 hello", ver=1)
    panel.receive("queued")
    panel.send("draft", "不要重复", ver=1)
    work = Client(path, "local")
    data, f = work.receive("draft")
    assert data[1] == "hello\n\n译文 hello" and f[1:3] == (0, 0)
    work.send("received", ver=f[4])
    panel.send("draft","待确认的草稿",ver=2)
    panel.receive("queued")
    data,first=work.receive("draft")
    assert data[1]=="待确认的草稿"
    work.close()
    time.sleep(.1)
    work=Client(path,"local")
    data,retry=work.receive("draft")
    assert data[1]=="待确认的草稿" and retry[4]==first[4] and retry[1:3]==(0,0)
    work.send("received",ver=retry[4])
    panel.send("process", "slow", "translate", seq=2)
    wait_until(lambda: len(server.calls) == 2)
    panel.send("process", "new", "translate", seq=3)
    assert panel.receive("result")[1][3] == 3
    panel.send("process", "slow cancel", "translate", seq=4)
    wait_until(lambda: len(server.calls) == 4)
    panel.send("cancel")
    time.sleep(.65)
    panel.send("process", "after", "translate", seq=5)
    assert panel.receive("result")[1][3] == 5
    work.setting("toolbox.translate", "system")
    text="The blue notebook is on the table."
    helper=exe.parents[1]/"Helpers/RCodeTranslation"
    offline=subprocess.run(["/usr/bin/sandbox-exec","-p",'(version 1)(allow default)(deny network-outbound (remote ip "*:*"))',
                            str(helper),"auto","zh-Hans"],input=text,text=True,capture_output=True,timeout=30)
    assert offline.returncode in (0,2,3,5),offline
    panel.sock.settimeout(35)
    panel.send("process",text,"translate",seq=6)
    if not offline.returncode:
        result=panel.receive("result")[0][1]
        assert result==offline.stdout and "蓝" in result,result
        print("断网系统翻译与常驻后台一致",result)
    else:
        panel.receive("error")
        print("系统翻译无对应语言包或系统不支持，未切换至网络")
    panel.send("process",text,"translate","zz",seq=61)
    panel.receive("error")
    assert len(server.calls) == 5
    work.setting("toolbox.translate", "ai")
    work.setting("toolbox.translateAgent", "unknown")
    panel.send("process", "bad profile", "translate", seq=7)
    panel.receive("error")
    assert len(server.calls) == 5
    work.setting("toolbox.translateAgent", "translate1")
    work.setting("toolbox.translate","both")
    panel.send("process",text,"translate",seq=8)
    def next_translation():
        while True:
            event,fields=panel.receive()
            if event[0] not in ("prefs","status"):
                assert fields[3]==8
                return event
    lines={v[0]:v[1] for v in [next_translation(),next_translation()]}
    assert lines["result"]=="译文 "+text and lines["localResult"]
    if not offline.returncode: assert lines["localResult"]==offline.stdout
    before=len(server.calls)
    panel.send("process",text,"translate",seq=8,i1=2)
    assert panel.receive("localResult")[0][1]==lines["localResult"] and len(server.calls)==before
    panel.send("process",text,"translate",seq=8,i1=1)
    assert panel.receive("result")[0][1]==lines["result"] and len(server.calls)==before+1
    work.setting("toolbox.translate","ai")
    print("本机与模型双结果、独立重试及请求数通过")
    second = Client(path, "other-window")
    work.send("testText", "requester", project=87, thread=32)
    data, f = work.receive("draft")
    assert f[1:3] == (87, 32) and data[1] == "译文 requester"
    work.send("received", ver=f[4])
    second.close()
    work.setting("toolbox.speech","cloud")
    work.setting("toolbox.voiceAgent","test-voice")
    work.setting("toolbox.voiceModel","voice-fixture")
    speech=Client(path,"tool:voice")
    assert json.loads(speech.prefs[0][1])["toolbox.whisperAPI"]
    stamp=speech.prefs[1][4]
    wav=path/"toolbox/data/recordings/sample.wav"
    wav.parent.mkdir(parents=True, exist_ok=True)
    import wave
    with wave.open(str(wav),"wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(16000)
        f.writeframes(bytes(3200))
    speech.send("transcribe",str(wav),"whisperAPI",ver=stamp,seq=1)
    assert speech.receive("transcript")[0][1]=="测试转写"
    work.setting("toolbox.voiceAgent","test-other")
    speech.send("transcribe",str(wav),"whisperAPI",ver=stamp,seq=2)
    speech.receive("error")
    assert server.audio==1
    speech.close()
    work.setting("toolbox.voiceAgent","chat-audio")
    work.setting("toolbox.voiceModel","chat-audio")
    speech=Client(path,"tool:voice")
    assert json.loads(speech.prefs[0][1])["toolbox.audioChat"]
    speech.send("transcribe",str(wav),"whisperAPI",ver=speech.prefs[1][4],seq=3)
    assert speech.receive("transcript")[0][1]=="多模态识别"
    speech.close()
    work.setting("toolbox.rewrite",True)
    work.setting("toolbox.voiceApps",json.dumps({"com.example.fixture":"bullets"}))
    speech=Client(path,"tool:voice")
    before=len(server.calls)
    speech.send("polishVoice","修改","选中的原文",ver=speech.prefs[1][4],seq=4)
    speech.receive("error")
    assert len(server.calls)==before
    speech.send("polishVoice","会议安排",None,"com.example.fixture",ver=speech.prefs[1][4],seq=5)
    assert "会议安排" in speech.receive("result")[0][1]
    work.setting("toolbox.editSelection",True)
    options,fields=speech.receive("prefs")
    assert json.loads(options[1])["toolbox.editSelection"]
    speech.send("polishVoice","改成问句","今天开会",ver=fields[4],seq=6)
    edited=speech.receive("result")[0][1]
    assert "今天开会" in edited and "改成问句" in edited
    speech.close()
    work.setting("toolbox.rewrite",False)
    work.setting("toolbox.editSelection",False)
    print("应用润色规则、口述改写和关闭后禁止传送选区通过")
    history=Client(path,"tool:history")
    history.send("history","测试转写")
    rows=json.loads(history.receive("entries")[0][1])
    assert len(rows)==1 and rows[0]["source"]==str(wav)
    history.send("history","",i1=1)
    failed=json.loads(history.receive("entries")[0][1])
    assert len(failed)==1 and failed[0]["source"]==str(wav)
    speech=Client(path,"tool:voice")
    history.send("reviewAudio",failed[0]["source"])
    assert speech.receive("show")[0][3]==str(wav)
    assert server.audio==1
    history.send("reviewAudio",str(path/"agents.json"))
    history.receive("error")
    speech.close()
    history.close()
    work.setting("toolbox.speech","funASR")
    print("语音表单、模型与切换档案后阻止旧录音上传通过")
    for removed in ("words","importWords","exportWords","star","lookup","commands","workflow","runFlow","generate","makeImage","leftHalf","rightHalf","restore","windowSettings"):
        panel.send(removed)
        panel.receive("error")
    print("单词本、工作流、独立生图与窗口管理动作全部被拒绝")
    print("关窗翻译、请求路由、取消、失效档案与本地模式通过")
    notes = Client(path, "tool:notes")
    notes.send("saveNote", "第一版\n中文 🎉", "测试标题")
    saved,version=notes.receive("saved")
    notes.send("notes", "中文")
    item = json.loads(notes.receive("entries")[0][1])[0]
    assert saved[2]==item["id"] and version[4]==int(item["time"])
    for i in range(2):
        notes.send("saveNote", "第二版", "标题", item["id"], ver=int(item["time"]))
        notes.receive("saved" if i==0 else "error")
    notes.send("versions", item["id"])
    versions = json.loads(notes.receive("entries")[0][1])
    assert len(versions)==1 and versions[0]["body"]=="第一版\n中文 🎉"
    for op, filt in (("trashNote",1), ("restoreNote",0)):
        notes.send(op,item["id"])
        notes.receive("saved")
        notes.send("notes", "第二版", i1=filt)
        assert json.loads(notes.receive("entries")[0][1])[0]["id"]==item["id"]
    clips = Client(path, "tool:clipboard")
    for _ in range(2):
        work.send("clipText", "文字片段", "com.example.fixture")
    work.send("status")
    work.receive("status")
    clips.send("clipboard", "文字")
    assert len(json.loads(clips.receive("entries")[0][1]))==1
    folder=path/"toolbox/data"
    assert not (folder/"word-book.sqlite").exists()
    db=folder/"notes.sqlite"
    source=path/"old-notes.sqlite"
    with sqlite3.connect(db) as origin,sqlite3.connect(source) as copy:
        origin.backup(copy)
        copy.execute("update note_revisions set note_id='old-id'")
        copy.execute("update notes set id='old-id'")
    previous=source.read_bytes()
    for _ in range(2):
        notes.send("importNotes",str(source))
        notes.receive("saved")
    assert source.read_bytes()==previous
    with sqlite3.connect(db) as c:
        assert c.execute("select count(*) from notes").fetchone()[0]==2
        assert c.execute("select count(*) from note_revisions").fetchone()[0]==2
    with sqlite3.connect(folder/"backup-c99"/db.name) as c:
        assert c.execute("pragma integrity_check").fetchone()==("ok",)
    print("笔记版本、并发保护、回收站、剪贴板、备份和只读重复导入通过")
    if os.environ.get("RCODE_OLD_SAMPLE"):
        old=Path(os.environ["RCODE_OLD_SAMPLE"])
        from_dir=path/"legacy"
        from_dir.mkdir(exist_ok=True)
        for f in old.glob(db.name+"*"):
            shutil.copyfile(f,from_dir/f.name)
        with sqlite3.connect(from_dir/db.name) as old_db:
            old_rows=list(old_db.execute("select * from notes where deleted_at is null"))
            assert old_rows
        for _ in range(2):
            notes.send("importNotes",str(from_dir/db.name))
            notes.receive("saved")
        with sqlite3.connect(db) as dest:
            for row in old_rows:
                assert dest.execute("select * from notes where id=?",(row[0],)).fetchone()==row
        print("0.4.0 原生工具样本逐列对照和重复导入通过")
    note_body = "## 决定\n优先离线处理，保留原始图片。\n\n## 核对清单\n- [x] 读取现有资料\n- [ ] 对照导出的 Markdown"
    notes.send("saveNote",note_body,"工具箱测试记录",None,json.dumps(["计划","RCode"]),i1=1)
    notes.receive("saved")
    notes.send("notes","","tag","计划")
    listed=notes.receive("entries")[0]
    selected=json.loads(listed[1])
    assert len(selected)==1 and selected[0]["kind"]=="screenshot"
    assert any(x["scope"]=="tag" and x["value"]=="计划" and x["count"]==1 for x in json.loads(listed[3]))
    notes.send("saveNote",note_body+"!",selected[0]["title"],selected[0]["id"],ver=int(selected[0]["time"]))
    changed,version=notes.receive("saved")
    notes.send("saveNote",note_body,selected[0]["title"],changed[2],ver=version[4])
    notes.receive("saved")
    notes.send("pinNote",selected[0]["id"])
    notes.receive("saved")
    notes.send("notes","","pin")
    restored=json.loads(notes.receive("entries")[0][1])[0]
    assert restored["body"]==restored["original"]==note_body
    paths=json.dumps(["/tmp/example.md","/tmp/checklist.png"])
    png=(root/"tests/unit/data/images/t.png").read_bytes()
    for _ in range(2):
        work.send("clipImage","image","com.example.fixture",None,png)
        work.send("clipFiles",paths,"com.example.fixture")
    clips.send("clipboard","","type","image")
    entries=json.loads(clips.receive("entries")[0][1])
    assert len(entries)==1 and Path(entries[0]["image"]).read_bytes()==png
    assert len(list((folder/"clipboard-images").glob("*.png")))==1
    clips.send("clipPreview",entries[0]["image"])
    assert clips.receive("clipPreview")[1][6]>0
    clips.send("clipboard","","type","files")
    entries=json.loads(clips.receive("entries")[0][1])
    assert len(entries)==1 and entries[0]["files"]==paths
    work.send("clipText","https://example.com","com.apple.Safari")
    clips.send("clipboard","文字片段")
    snippet=json.loads(clips.receive("entries")[0][1])[0]
    clips.send("snippet",snippet["id"],"常用回复","reply42")
    clips.receive("saved")
    clips.send("clipboard","REPLY42","app","com.example.fixture")
    assert json.loads(clips.receive("entries")[0][1])[0]["alias"]=="reply42"
    clips.send("clipboard","REPLY42","app","com.apple.Safari")
    assert not json.loads(clips.receive("entries")[0][1])
    for op,key,value in (("clipPause","toolbox.clipboard",False),("clipView","toolbox.clipList",True)):
        for flag in (1,0):
            clips.send(op,i1=flag)
            prefs=json.loads(clips.receive("prefs")[0][1])
            assert prefs[key]==(value if flag else not value)
    work.send("clipText","已固定","com.example.fixture")
    clips.send("clipboard","已固定")
    pinned=json.loads(clips.receive("entries")[0][1])[0]
    clips.send("pinClip",pinned["id"])
    clips.receive("saved")
    work.send("clipText","过期样本","com.example.fixture")
    clips.send("clipboard","过期样本")
    assert len(json.loads(clips.receive("entries")[0][1]))==1
    with sqlite3.connect(folder/"clipboard.sqlite") as db:
        db.execute("update clipboard_items set date=0 where text in ('文字片段','过期样本','已固定')")
    work.send("clipText","新增记录","com.example.fixture")
    clips.send("clipboard","过期样本")
    assert not json.loads(clips.receive("entries")[0][1])
    clips.send("clipboard","","snippets")
    assert json.loads(clips.receive("entries")[0][1])[0]["title"]=="常用回复"
    clips.send("clipboard","已固定",i1=1)
    assert len(json.loads(clips.receive("entries")[0][1]))==1
    print("笔记标签与来源、图片及多文件剪贴板、重复采集、片段和保留策略通过")
    notes.send("exportNotes",str(path),"md")
    output=Path(notes.receive("exported")[0][1])
    sample=next(output.glob("*工具箱测试记录.md"))
    assert sample.read_text().endswith(note_body)
    assert json.loads(next(s[6:] for s in sample.read_text().splitlines() if s.startswith("tags: ")))==["计划","RCode"]
    plain=path/"note.md"
    plain.write_text("# 导入测试标题\nMarkdown body")
    notes.send("importMarkdown",json.dumps([str(sample),str(plain),str(folder/"notes.sqlite")]))
    saved,fields=notes.receive("saved")
    assert fields[6:8]==(2,1),fields
    notes.send("notes","工具箱测试记录","kind","import")
    match=json.loads(notes.receive("entries")[0][1])
    assert len(match)==1 and match[0]["body"]==note_body and json.loads(match[0]["tags"])==["计划","RCode"],match
    notes.send("notes","Markdown body")
    assert json.loads(notes.receive("entries")[0][1])[0]["title"]=="导入测试标题"
    print("批量笔记往返保留正文和标签通过")
    for c in [panel,notes,clips,work]:
        c.close()


def capture_actions(path,server):
    work=Client(path,"local")
    work.setting("ui.language","zh-CN")
    work.setting("toolbox.translateAgent","translate1")
    work.setting("toolbox.translateModel","fixture")
    work.send("translate","Hello from RCode")
    def picture(name):
        f=path/(name+".png")
        return f.is_file() and f.read_bytes().endswith(b"IEND\xaeB\x60\x82")
    wait_until(lambda: picture("translate"))
    (path/"translate.png").rename(path/"sample.png")
    subprocess.run(["ffmpeg","-v","error","-i",str(path/"sample.png"),"-vf",
                    "scale=840:400:force_original_aspect_ratio=decrease,pad=990:680:(ow-iw)/2:(oh-ih)/2:color=0x34363c",
                    "-frames:v","1",str(path/"desktop.png")],check=True)
    work.send("testImage",i1=1,project=710,thread=28)
    work.sock.settimeout(30)
    draft,fields=work.receive("draft")
    assert fields[1:3]==(710,28) and draft[2], (fields,draft[:2])
    assert struct.unpack(">II",Path(draft[2]).read_bytes()[16:24])==(792,476)
    work.send("received",ver=fields[4])
    wait_until(lambda: picture("capture"))
    stages=["frame-kept","mark-kept","style-closed","ocr-kept","ocr","translate-kept","translate","ask-kept"]
    assert all(picture(s) for s in stages),[s for s in stages if not picture(s)]
    assert len(server.calls)==2 and "hello" in server.calls[-1][-1].lower(),server.calls
    assert struct.unpack(">II",(path/"ocr-kept.png").read_bytes()[16:24])[0]>700
    assert struct.unpack(">II",(path/"translate.png").read_bytes()[16:24])[0]==390
    work.close()
    print("连续美化、标注样式、手动收起、取字与翻译独立窗口、问 AI 原图交接和截图保留通过")


def windows(path):
    work=Client(path,"local")
    work.setting("ui.language","zh-CN")
    work.send("status")
    status=json.loads(work.receive("status")[0][1])
    assert all(isinstance(status[name],bool) for name in ("mic","speech","ax","screen","camera","input"))
    print("当前系统权限",status)
    work.send("permissions")
    assert work.receive("settings")[0][1]=="permissions"
    for op in ("notes","clipboard","translate","voice","record","history"):
        work.send(op,"hello" if op=="translate" else None)
        shot=path/(op+".png")
        wait_until(lambda: shot.is_file() and shot.read_bytes().endswith(b"IEND\xaeB`\x82"))
        assert shot.stat().st_size>4500, (op,shot.stat().st_size)
        if op=="translate":
            assert struct.unpack(">II",shot.read_bytes()[16:24])==(390,140)
        if os.getenv("RCODE_KEEP_SHOTS"):
            shutil.copy(path/(op+".png"),Path(os.environ["RCODE_KEEP_SHOTS"])/(op+".png"))
    other=Client(path,"secondary")
    speech=Client(path,"tool:voice")
    other.send("voice",project=710,thread=28)
    assert speech.receive("show")[1][1:3]==(710,28)
    speech.send("draft","原窗口",seq=1,ver=1,project=710,thread=28)
    speech.receive("queued")
    text,route=other.receive("draft")
    assert text[1]=="原窗口" and route[1:3]==(710,28)
    other.send("received",ver=route[4])
    other.send("voice",project=711,thread=29)
    speech.receive("show")
    speech.send("draft","旧会话",seq=2,ver=2,project=710,thread=28)
    speech.receive("queued")
    text,route=work.receive("draft")
    assert text[1]=="旧会话" and route[1:3]==(0,0)
    work.send("received",ver=route[4])
    other.close()
    speech.close()
    print("语音草稿返回原工作台，切换目标后保留为待选草稿通过")
    work.send("selected","selection example")
    wait_until(lambda: (path/"selection.png").is_file())
    cap=Client(path,"tool:capture")
    cap.sock.settimeout(25)
    cap.send("permissions")
    assert work.receive("settings")[0][1]=="permissions"
    print("权限状态及截图面板返回工作台权限页通过")
    captures=path/"toolbox/data/captures"
    captures.mkdir(parents=True,exist_ok=True)
    src=captures/"source.png"
    shutil.copy(path/"translate.png",src)
    cap.send("render",str(src),"[]","ocr",seq=1)
    raw=cap.receive("rendered")[0][3]
    assert raw and "hello" in raw.lower(),raw
    cap.send("render",str(src),"[[0,0,10000,10000,1]]","ocr",seq=2)
    masked=cap.receive("rendered")[0]
    assert masked[3] is None and masked[1]!=str(src)
    assert src.read_bytes()==(path/"translate.png").read_bytes()
    cap.send("draft",None,masked[1],ver=10)
    cap.receive("queued")
    draft,fields=work.receive("draft")
    assert draft[2]==masked[1] and Path(draft[2]).read_bytes()!=src.read_bytes()
    work.send("received",ver=fields[4])
    cap.send("render",str(src),"[[-1,0,10000,10000,1]]","draft",seq=3)
    cap.receive("error")
    labels=[
        [500,1500,3500,3500,0],[3800,1300,5400,4100,2],[800,7000,3000,7000,3],
        [9000,7000,5800,5300,4],[3200,8000,5700,8000,5,2,4,"",[[4300,7400],[5100,8900]]],
        [100,4200,5500,4500,6,1,6,"",[]],[7200,1000,9400,3000,7,0,4,"",[]],
        [4200,6000,4200,6000,8,3,4,"示例 A",[]],[8300,7700,8300,7700,9,0,4,"1",[]]]
    cap.send("render",str(src),json.dumps(labels),"save",seq=4)
    edited=Path(cap.receive("rendered")[0][1])
    assert edited!=src and edited.read_bytes()!=src.read_bytes()
    shutil.copy(edited,path/"annotated.png")
    cap.send("render",str(src),"[[0,0,100,100,9,10,3,0,[]]]","copy",seq=5)
    cap.receive("error")
    decorated={"marks":[[500,500,9500,9500,7,2,3,"",[],1,1]],"frame":[4,48,12,30,100]}
    cap.send("render",str(src),json.dumps(decorated),"save",seq=7)
    framed=Path(cap.receive("rendered")[0][1])
    assert struct.unpack(">II",framed.read_bytes()[16:24])==tuple(k+96 for k in struct.unpack(">II",src.read_bytes()[16:24]))
    if os.getenv("RCODE_KEEP_SHOTS"): shutil.copy(framed,Path(os.environ["RCODE_KEEP_SHOTS"])/"framed.png")
    decorated["frame"][1]=5000
    cap.send("render",str(src),json.dumps(decorated),"save",seq=8)
    cap.receive("error")
    clip=Client(path,"tool:clipboard")
    cap.send("captureHistory",masked[1])
    clip.send("clipboard","","app",identity["CFBundleIdentifier"])
    copied=json.loads(clip.receive("entries")[0][1])
    assert len(copied)==1 and Path(copied[0]["image"]).read_bytes()==Path(masked[1]).read_bytes()
    clip.send("editClip",copied[0]["image"])
    opened=cap.receive("show")[0][3]
    assert opened!=copied[0]["image"] and Path(opened).read_bytes()==Path(masked[1]).read_bytes()
    cap.send("captureHistory",str(src))
    clip.send("clipboard","","app",identity["CFBundleIdentifier"])
    pair=[v["image"] for v in json.loads(clip.receive("entries")[0][1])]
    assert len(pair)==2
    w,h=struct.unpack(">II",src.read_bytes()[16:24])
    for arrangement,expected in [(0,(w+32,h*2+48)),(1,(w*2+48,h+32)),(2,(w*2+48,h+32))]:
        clip.send("stitch",json.dumps(pair),i1=arrangement,i2=16,i3=2)
        combined=Path(cap.receive("show")[0][3])
        assert struct.unpack(">II",combined.read_bytes()[16:24])==expected
    clip.send("stitch",json.dumps([str(src),pair[0]]),i1=0,i2=16,i3=2)
    clip.receive("error")
    print("剪贴板纵向、横向、网格拼图和拒绝库外路径通过")
    clip.send("editClip",str(src))
    clip.receive("error")
    clip.close()
    print("美化导出、非法边距拒绝、遮挡截图进入历史和再次编辑通过")
    cap.send("ocrText",raw)
    wait_until(lambda: (path/"ocr.png").is_file())
    cap.close()
    before=set(captures.glob("*.png"))
    # 给窗口等比例的独立画布，避免把窄翻译面板拉伸成整块测试屏幕。
    subprocess.run(["ffmpeg","-v","error","-i",str(edited),"-vf",
                    "scale=940:600:force_original_aspect_ratio=decrease,pad=990:680:(ow-iw)/2:(oh-ih)/2:color=0x34363c",
                    "-frames:v","1",str(path/"desktop.png")],check=True)
    work.send("testImage",i1=1)
    wait_until(lambda: (path/"capture.png").is_file())
    def cropped():
        expected=(792,476)
        for item in set(captures.glob("*.png"))-before:
            if struct.unpack(">II",item.read_bytes()[16:24])==expected:
                if os.getenv("RCODE_KEEP_SHOTS"):
                    shutil.copy(item,Path(os.environ["RCODE_KEEP_SHOTS"])/"crop.png")
                pixels=subprocess.check_output(["ffmpeg","-v","error","-i",str(item),"-pix_fmt","rgb24","-f","rawvideo","-"])
                def color(x,y):
                    i=3*(y*expected[0]+x)
                    return tuple(pixels[i:i+3])
                # 两行文字先复制、改色、放大、拖动，再撤销和重做。导出不应包含选中框。
                red,blue=color(448,59),color(516,190)
                assert red[0]>200 and red[1]<110 and blue[0]<105 and blue[2]>210,(red,blue)
                return True
    wait_until(cropped)
    print("冻结选区缩放、直接点文字工具、两行标注、复制、改色、拖动、撤销重做和成品像素核对通过")
    if os.getenv("RCODE_KEEP_SHOTS"):
        for op in ("selection","ocr","capture","capture-ready","annotated","canvas"):
            shot=path/(op+".png")
            wait_until(lambda: shot.read_bytes().endswith(b"IEND\xaeB`\x82"))
            shutil.copy(shot,Path(os.environ["RCODE_KEEP_SHOTS"])/shot.name)
    print("真实 Vision OCR、遮挡、异常坐标和成品文件交接通过")
    work.close()
    print("独立 CUI 窗口启动和渲染通过")


def voice(path, offline):
    work=Client(path,"local")
    work.setting("toolbox.speech","funASR")
    storage=path/"toolbox/data"
    if not offline:
        assert not (storage/"LocalModels").exists() and not (storage/"LocalRuntimes").exists()
        work.send("download")
        work.send("download")
        work.sock.settimeout(8)
        for _ in range(80):
            work.send(kind="CMD_PING")
            data,_=work.receive(kind="EV_PONG")
            if (storage/"LocalModels/funASR/prepared.json").exists():
                break
            time.sleep(1)
        assert (storage/"LocalModels/funASR/prepared.json").exists()
        assert len([p for p in (storage/"LocalRuntimes").rglob("*") if p.is_file() and not p.is_symlink()])==3
        assert len(list((storage/"LocalModels").rglob("model.int8.onnx")))==1
    panel=Client(path,"tool:voice")
    audio=storage/"recordings/test.wav"
    if not offline:
        audio.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(["say","-v","Tingting","-o",path/"sample.aiff","你好，今天我们测试语音输入，欢迎使用本地模型。"],check=True)
        subprocess.run(["afconvert","-f","WAVE","-d","LEI16@16000","-c","1",path/"sample.aiff",audio],check=True)
    panel.send("transcribe",str(audio),seq=8)
    data,f=panel.receive("transcript")
    assert f[3]==8 and "语音输入" in data[1]
    print("禁网重启" if offline else "按需下载",data[1],flush=True)
    panel.close()
    work.close()


def whisper_test(path,source,offline):
    large=source.name=="whisperkit-large-v3"
    key="whisperLocalLarge" if large else "whisperLocal"
    work=Client(path,"local")
    work.sock.settimeout(160)
    work.setting("toolbox.speech",key)
    storage=path/"toolbox/data"
    if not offline:
        assert not (storage/"LocalModels").exists()
        work.send("importModel",str(source.resolve()))
        assert work.receive("prepared")[0][1]==key
        assert not (storage/"LocalRuntimes").exists()
        assert (storage/"LocalModels"/key/"prepared.json").is_file()
    panel=Client(path,"tool:voice")
    panel.sock.settimeout(200)
    sample=storage/"recordings/test.wav"
    if not offline:
        sample.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(["say","-v","Tingting","-o",path/"sample.aiff","你好，今天我们测试语音输入，欢迎使用本地模型。"],check=True)
        subprocess.run(["afconvert","-f","WAVE","-d","LEI16@16000","-c","1",path/"sample.aiff",sample],check=True)
    panel.send("transcribe",str(sample),seq=9)
    raw,f=panel.receive("transcript")
    print(source.name,"禁网重启" if offline else "禁网导入",raw[1],flush=True)
    assert f[3]==9 and ("语音" in raw[1] or "語音" in raw[1])
    panel.close()
    work.close()


def services(path):
    work=Client(path,"local")
    work.setting("toolbox.translate","provider")
    panel=Client(path,"tool:translate")
    for i,service in enumerate(translators):
        work.setting("toolbox.trProfile","tr-"+service)
        for manual in (False,True):
            text=("manual " if manual else "")+"fixture 你好 + & $ ? 1234567890 𠮷"
            panel.send("process",text,"translate",seq=i*2+1+manual,i2=2 if manual else 0)
            reply,_=panel.receive("result")
            assert reply[1]==service, (reply,service)
    print("七种专用翻译的自动识别、手动原文语言、目标语言、签名和响应解析通过")
    work.close()
    panel.close()


translators={"deepl":"key:fx","google":"key","microsoft":"key | westus","baidu":"key | secret",
             "youdao":"key | secret","tencent":"key | secret","volcengine":"key | secret"}


def run():
    with tempfile.TemporaryDirectory(dir="/tmp",prefix="rcode-native-") as tmp, ThreadingHTTPServer(("127.0.0.1",0),LocalModel) as server:
        path=Path(tmp)
        server.calls=[]
        server.audio=0
        threading.Thread(target=server.serve_forever,daemon=True).start()
        profiles=[dict(id=name+"1", name=name, base="codex-cli", driver="codex", url=f"http://127.0.0.1:{server.server_port}/{name}/v1",
                       key="fixture-secret", wire="chat", models=["fixture"]) for name in ("translate","default")]
        for name in ("test-voice","test-other"):
            profiles.append(dict(id=name,name=name,base="codex-cli",wire="tools.whisperAPI",
                                 url=f"http://127.0.0.1:{server.server_port}/voice/v1",key="fixture-secret",models=["voice-fixture"]))
        for service,key in translators.items():
            profiles.append(dict(id="tr-"+service,name=service,base="codex-cli",wire="translate."+service,
                                 url="https://example.invalid",key=key,models=["fixture"]))
        profiles.append(dict(id="chat-audio",name="chat-audio",base="codex-cli",wire="tools.multimodalLLM",
            url=f"http://127.0.0.1:{server.server_port}/audio/v1",key="fixture-secret",models=["chat-audio"]))
        env=dict(PATH=os.environ["PATH"],HOME=tmp,RCODE_DATA_DIR=tmp,YCODE_SELFTEST=tmp,RCODE_C99_FIXTURE=str(path/"desktop.png"),YCODE_TRAY_TEST=str(path/"tray"),
                 YCODE_SHOT_DIR=tmp,RCODE_PANEL_PROBE="1",SHELL="/bin/sh",USER=os.environ["USER"],LANG="en_US.UTF-8")
        if os.getenv("RCODE_C99_MOVIE"):
            env["RCODE_C99_MOVIE"]=os.environ["RCODE_C99_MOVIE"]
        if os.getenv("RCODE_TEST_DARK"): env["YCODE_DARK"]="1"
        capture="--capture" in sys.argv
        if capture: env["RCODE_PANEL_PROBE"]="capture-ask" if "--ask-first" in sys.argv else "capture"
        realtime="--realtime" in sys.argv
        if realtime:
            import rcode_realtime
            websocket=rcode_realtime.start(env,profiles)
        (path/"agents.json").write_text(json.dumps(profiles))
        audio="--download" in sys.argv
        whisper=Path(sys.argv[sys.argv.index("--whisper")+1]) if "--whisper" in sys.argv else None
        translation="--translation" in sys.argv
        if translation:
            mock=path/"curl"
            mock.write_text("#!/bin/sh\nexec "+sys.executable+" "+str(root/"tests/rcode-translate.py")+' "$@"\n')
            mock.chmod(0o700)
            env["YCODE_TEST_BIN"]=tmp
        for i in range(1 if capture or translation or realtime else 2):
            with (path/"log").open("ab") as log:
                command=[exe,"--core"]
                if translation or whisper or (audio and i):
                    command[:0]=["/usr/bin/sandbox-exec","-p",'(version 1) (allow default) (deny network-outbound (remote ip "*:*"))']
                p=subprocess.Popen(command,env=env,stdout=log,stderr=log)
                try:
                    wait_until(lambda: (path/"tray").exists() and (path/"run/core.sock").exists())
                    if capture:
                        capture_actions(path,server)
                    elif realtime:
                        rcode_realtime.check(Client,path)
                    elif translation:
                        services(path)
                    elif whisper:
                        whisper_test(path,whisper,bool(i))
                    elif audio:
                        voice(path,bool(i))
                    elif not i:
                        exercise(path,server)
                    else:
                        windows(path)
                except BaseException:
                    print((path/"log").read_text()[-1000:])
                    raise
                finally:
                    if capture and os.getenv("RCODE_KEEP_SHOTS"):
                        for image in path.glob("*.png"):
                            shutil.copy(image,Path(os.environ["RCODE_KEEP_SHOTS"])/image.name)
                    (path/"tray.stop").touch()
                    assert p.wait(timeout=10)==0
                    (path/"tray").unlink(missing_ok=True)
        log=(path/"log").read_bytes()
        assert b"fixture-secret" not in log
        assert b"runtime error:" not in log and b"ERROR: AddressSanitizer" not in log, log[-1500:]
        if realtime: websocket.shutdown()
        server.shutdown()


if __name__=="__main__":
    run()
