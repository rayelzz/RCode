"""工具箱的测试：真实的程序和窗口，RCode、模型和在线服务都是模拟的（tests/toolbox_host.py）。

tests/toolbox.py [程序]  加一项或几项：
  pages tools store voice windows images capture ask capture-dark translation realtime     默认的一组，各自独立，一起跑
  download    下载并使用本机语音模型（要联网，几百 MB）
  whisper=<文件夹>    导入 WhisperKit 模型并识别
窗口图片留在 $RCODE_KEEP_SHOTS。"""
from concurrent.futures import ThreadPoolExecutor
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import base64
import importlib.util
import json
import os
import shutil
import sqlite3
import struct
import subprocess
import sys
import tempfile
import threading
import time
import wave

from core_client import root, wait_until
from toolbox_host import Client, Host

DEFAULT = ["pages", "tools", "store", "voice", "windows", "images", "capture", "ask", "translation", "realtime"]
OFFLINE = ["/usr/bin/sandbox-exec", "-p", '(version 1) (allow default) (deny network-outbound (remote ip "*:*"))']
TARGET = {"window": 3, "project": 710, "thread": 28, "folder": "/tmp/fixture"}
TRANSLATORS = {"deepl": "key:fx", "google": "key", "microsoft": "key | westus", "baidu": "key | secret",
               "youdao": "key | secret", "tencent": "key | secret", "volcengine": "key | secret"}
SAMPLE = "你好，今天我们测试语音输入，欢迎使用本地模型。"


class Speech(BaseHTTPRequestHandler):
    """在线语音识别：上传音频文件的接口，和对话模型听音频的接口"""

    def log_message(self, *args):
        pass

    def do_POST(self):
        raw = self.rfile.read(int(self.headers["Content-Length"]))
        if self.path == "/ollama/v1/chat/completions":
            data = json.loads(raw)
            assert data["model"] == "local-fixture" and not self.headers["Authorization"]
            return self.reply({"choices": [{"message": {"content": "本机 " + data["messages"][-1]["content"]}}]} if self.server.ollama else {"error": "off"})
        assert self.headers["Authorization"] == "Bearer fixture-secret"
        self.server.audio += 1
        if self.path == "/voice/v1/audio/transcriptions":
            assert b'name="file"' in raw and b"RIFF" in raw and b"voice-fixture" in raw
            reply = {"text": "测试转写"}
        else:
            data = json.loads(raw)
            assert self.path == "/audio/v1/chat/completions" and data["model"] == "chat-audio"
            audio = data["messages"][1]["content"][0]["input_audio"]
            assert audio["format"] == "wav" and base64.b64decode(audio["data"]).startswith(b"RIFF")
            reply = {"choices": [{"message": {"content": "多模态识别"}}]}
        self.reply(reply)

    def reply(self, reply):
        self.send_response(200)
        self.end_headers()
        self.wfile.write(json.dumps(reply).encode())


def model(provider, name, system, text):
    if text == "会议安排":
        assert "按要点分行" in system
    if text.startswith("slow"):
        time.sleep(.5)
    return None if text.startswith("fail") else "译文 " + text


def png(path):
    return path.is_file() and path.read_bytes().endswith(b"IEND\xaeB`\x82")


def dimensions(path):
    return struct.unpack(">II", Path(path).read_bytes()[16:24])


def nodes(tree, kind=None):
    for n in tree.get("children", []):
        if kind in (None, n["type"]):
            yield n
        yield from nodes(n, kind)


def keep(*paths):
    if os.getenv("RCODE_KEEP_SHOTS"):
        for p in paths:
            shutil.copy(p, os.environ["RCODE_KEEP_SHOTS"])


def entries(client, *what, **more):
    client.send(*what, **more)
    return json.loads(client.receive("entries")[0][1])


# ---- 设置页和命令 ----

def pages(host, path, server):
    """两个设置页，和页面上每种控件的动作"""
    assert host.info["serverInfo"]["version"] == json.loads((root / "packaging/plugins/toolbox/rcode-plugin.json").read_text())["version"]
    tools = {t["name"]: t for t in host.ask("tools/list")["tools"]}
    manifest = json.loads((root / "packaging/plugins/toolbox/rcode-plugin.json").read_text())
    assert set(tools) == {c["id"] for c in manifest["contributes"]["commands"]}
    assert tools["shot"]["_meta"]["rcode/shortcut"] == "⌥⌘A" and tools["shot"]["title"] == "截图"
    assert "_meta" not in tools["record"]
    assert {r["uri"] for r in host.ask("resources/list")["resources"]} == {"panel://" + p["id"] for p in manifest["contributes"]["panels"]}
    host.ask("resources/read", {"uri": "panel://nope"}, error=True)
    host.ask("tools/call", {"name": "nope"}, error=True)
    host.ask("nope", error=True)

    def find(do, **arguments):
        got = [n for n in nodes(host.page()) if n.get("do") == do and all(n.get("with", {}).get(k) == v for k, v in arguments.items())]
        assert got, (do, arguments)
        return got[0]

    saved = lambda: json.loads((path / "toolbox/settings.json").read_text())
    for key in ("toolbox.enabled", "toolbox.clipboard", "toolbox.selection"):
        assert find("set", key=key)["value"] is True
        host.call("set", {"key": key, "value": False})
        assert find("set", key=key)["value"] is False
        host.call("set", {"key": key, "value": True})
    for key, value in (("toolbox.enabled", "yes"), ("toolbox.clipCount", "7"), ("toolbox.translateAgent", "translate1"), ("toolbox.nope", True)):
        host.call("set", {"key": key, "value": value})   # 不认识的项和值都不收
    host.call("set", {"key": "toolbox.vocabulary", "value": "RCode, 工作树"})
    assert find("set", key="toolbox.vocabulary")["value"] == "RCode, 工作树"
    host.call("set", {"key": "toolbox.vocabulary", "value": "长" * 2000})
    assert host.toast()["tone"] == "danger"
    wait_until(lambda: (path / "toolbox/settings.json").exists() and saved().get("toolbox.vocabulary") == "RCode, 工作树")
    assert not {"toolbox.nope", "toolbox.clipCount", "toolbox.translateAgent"} & set(saved())
    # 模型：供应商和模型一起选，空的沿用默认
    pick = find("model", task="translate")
    assert pick["of"] == "text" and "provider" not in pick and pick["options"][0]["checked"]
    host.call("model", {"task": "translate", "value": {"provider": "translate1", "model": "fixture"}})
    pick = find("model", task="translate")
    assert (pick["provider"], pick["model"]) == ("translate1", "fixture") and not pick["options"][0].get("checked")
    host.call("model", {"task": "translate", "value": ""})
    assert "provider" not in find("model", task="translate")
    host.call("model", {"task": "", "value": "ollama"})
    host.page()
    host.call("model", {"task": "", "value": ""})
    host.call("model", {"task": "voice", "value": "funASR"})
    assert [o["value"] for o in find("model", task="voice")["options"] if o.get("checked")] == ["funASR"]
    # 翻译来源可以多选，最后一个不能取消
    ticked = lambda: {o["value"]: o.get("disabled", False) for o in find("sources")["options"] if o.get("checked")}
    assert ticked() == {"ai": True}
    host.call("sources", {"value": "system"})
    host.call("sources", {"value": "at:tr-deepl"})
    assert ticked() == {"ai": False, "system": False, "at:tr-deepl": False}
    host.call("sources", {"value": "ai"})
    host.call("sources", {"value": "system"})
    host.call("sources", {"value": "at:tr-deepl"})
    assert ticked() == {"at:tr-deepl": True}
    host.call("from", {"value": "ja"})
    host.call("to", {"value": "ja"})
    assert find("to")["value"] == "ja" and find("from")["value"] != "ja"
    # 应用各自的语音风格（整理语音时才有）、划词按钮的顺序
    host.call("style", {"value": "formal"})
    host.call("app", {"value": "com.example.fixture"})
    host.call("app-style", {"app": "com.example.fixture", "value": "bullets"})
    assert find("app-style", app="com.example.fixture")["value"] == "bullets"
    host.call("app-drop", {"app": "com.example.fixture"})
    order = lambda: [n["with"]["tool"] for n in nodes(host.page()) if n.get("do") == "up"]
    before = order()
    host.call("down", {"tool": before[0]})
    assert order()[:2] == [before[1], before[0]]
    host.call("keep", {"value": "long"})
    assert find("keep")["value"] == "long"
    # 权限由主线程查好再送来，页面随后更新
    wait_until(lambda: any("permission" == n.get("do") or n.get("tone") == "success" for n in nodes(host.page())))
    print("设置页的控件、可选值限制和保存通过")
    keys = {n["with"]["action"]: n["value"] for n in nodes(host.page("keys"), "shortcut")}
    assert keys["shot"] == "tap:cmd+alt+a" and keys["voice"] == "hold:fn" and "translate" not in keys
    host.updated.clear()
    assert host.call("key", {"action": "record", "value": "tap:cmd+alt+a"})["isError"]
    assert not host.call("key", {"action": "record", "value": "tap:cmd+alt+r"}).get("isError")
    host.call("key", {"action": "shot", "value": ""})
    keys = {n["with"]["action"]: n["value"] for n in nodes(host.page("keys"), "shortcut")}
    assert keys["record"] == "tap:cmd+alt+r" and not keys["shot"], keys
    wait_until(lambda: "panel://keys" in host.updated)
    tools = {t["name"]: t for t in host.ask("tools/list")["tools"]}
    assert "_meta" not in tools["shot"] and tools["record"]["_meta"]["rcode/shortcut"] == "⌥⌘R"
    host.tell("notifications/rcode/settings", {"language": "en-US", "theme": "dark"})
    assert {t["name"]: t for t in host.ask("tools/list")["tools"]}["shot"]["title"] == "Screenshot"
    assert host.page()["title"] == "Toolbox"
    reads = host.provider_reads
    host.providers = []
    host.tell("notifications/rcode/providers")
    wait_until(lambda: host.provider_reads == reads + 1)
    wait_until(lambda: [o["value"] for o in find("sources")["options"] if o.get("checked")] == ["at:"])
    print("快捷键冲突和清除、界面语言、供应商变化通过")


def tools(host, path, server):
    """翻译窗口：划词、草稿、取消、失效的供应商、本机翻译和双结果"""
    desk = Client(host.data, "tool:desk")
    recorder = Client(host.data, "tool:record")
    version = recorder.prefs[1][4]
    for option, value in (("gif", 1), ("mic", 1), ("audio", 1), ("cursor", 0)):
        recorder.send("recordOption", option, i1=value)
    recorder.done()
    recorder.close()
    recorder = Client(host.data, "tool:record")
    saved = json.loads(recorder.prefs[0][1])
    assert recorder.prefs[1][4] == version
    assert saved["toolbox.recordFormat"] == "gif" and saved["toolbox.recordMic"] and saved["toolbox.recordAudio"]
    assert not saved["toolbox.recordCursor"]
    recorder.close()
    print("录屏偏好跨窗口保留，语音版本不变")
    host.call("model", {"task": "translate", "value": {"provider": "translate1", "model": "fixture"}})
    host.call("model", {"task": "", "value": {"provider": "default1", "model": "fixture"}})
    panel = Client(host.data, "tool:translate")
    host.call("set", {"key": "toolbox.selection", "value": False})
    desk.send("selected", "disabled")
    desk.done()
    host.call("set", {"key": "toolbox.selection", "value": True})
    desk.send("selected", "hello", "local.rcode-test.target", i1=-250, i2=800, i3=421)
    content, fields = panel.receive("show")
    assert content[1:4] == ["selected", "hello", "local.rcode-test.target"] and fields[6:9] == (-250, 800, 421)
    host.tell("notifications/rcode/selection", {"text": "在 RCode 里选中"})
    assert panel.receive("show")[0][1:3] == ["selected", "在 RCode 里选中"]
    assert not host.asks
    print("自动划词开关、跨屏鼠标落点、选中后零模型请求通过")
    host.call("translate", {"text": "直接翻译"}, TARGET)
    assert panel.receive("show")[0][1:3] == ["translate", "直接翻译"]
    panel.send("process", "hello", "translate", seq=1)
    data, f = panel.receive("result")
    assert f[3] == 1 and data[1] == "译文 hello"
    assert [(a[0], a[1], a[3]) for a in host.asks] == [("translate1", "fixture", "hello")], host.asks
    panel.send("draft", "hello\n\n译文 hello", ver=1)
    panel.receive("queued")
    panel.send("draft", "不要重复", ver=1)
    draft = host.draft()
    assert draft == {"text": "hello\n\n译文 hello"}, draft
    host.refuse_drafts = True
    panel.send("draft", "放不下的草稿", ver=2)
    assert host.toast()["tone"] == "danger"
    host.refuse_drafts = False
    panel.receive("queued")
    panel.send("process", "slow", "translate", seq=2)
    wait_until(lambda: len(host.asks) == 2)
    panel.send("process", "new", "translate", seq=3)
    assert panel.receive("result")[1][3] == 3
    panel.send("process", "slow cancel", "translate", seq=4)
    wait_until(lambda: len(host.asks) == 4)
    panel.send("cancel")
    wait_until(lambda: len(host.cancelled) == 2)
    time.sleep(.6)
    panel.send("process", "after", "translate", seq=5)
    assert panel.receive("result")[1][3] == 5
    panel.send("process", "fail", "translate", seq=6)
    panel.receive("error")
    host.call("sources", {"value": "system"})
    host.call("sources", {"value": "ai"})
    text = "The blue notebook is on the table."
    helper = Path(host.p.args[-1]).parent / "RCodeTranslation"
    offline = subprocess.run([*OFFLINE, helper, "auto", "zh-Hans"], input=text, text=True, capture_output=True, timeout=30)
    assert offline.returncode in (0, 2, 3, 5), offline
    panel.sock.settimeout(35)
    panel.send("process", text, "translate", seq=7)
    if not offline.returncode:
        result = panel.receive("result")[0][1]
        assert result == offline.stdout and "蓝" in result, result
        print("断网的系统翻译结果一致", result)
    else:
        panel.receive("error")
        print("系统翻译没有对应的语言包，没有改用网络")
    panel.send("process", text, "translate", "zz", seq=61)
    panel.receive("error")
    asked = len(host.asks)
    host.call("sources", {"value": "ai"})
    host.call("sources", {"value": "system"})
    host.call("model", {"task": "translate", "value": {"provider": "unknown", "model": "x"}})
    panel.send("process", "bad profile", "translate", seq=7)
    panel.receive("error")
    assert len(host.asks) == asked + 1   # RCode 拒绝，没有换成别的供应商
    host.call("model", {"task": "translate", "value": {"provider": "translate1", "model": "fixture"}})
    host.call("sources", {"value": "system"})
    panel.send("process", text, "translate", seq=8)

    def next_translation():
        while True:
            event, fields = panel.receive()
            if event[0] not in ("prefs", "status"):
                assert fields[3] == 8
                return event
    lines = {v[0]: v[1] for v in [next_translation(), next_translation()]}
    assert lines["result"] == "译文 " + text and lines["localResult"]
    if not offline.returncode:
        assert lines["localResult"] == offline.stdout
    before = len(host.asks)
    panel.send("process", text, "translate", seq=8, i1=2)
    assert panel.receive("localResult")[0][1] == lines["localResult"] and len(host.asks) == before
    panel.send("process", text, "translate", seq=8, i1=1)
    assert panel.receive("result")[0][1] == lines["result"] and len(host.asks) == before + 1
    host.call("sources", {"value": "system"})
    print("本机与模型双结果、独立重试及请求数通过")
    # 本机 Ollama 不经过 RCode。服务没开时如实说明
    host.call("model", {"task": "", "value": "ollama"})
    host.call("set", {"key": "toolbox.localText", "value": "local-fixture"})
    asked = len(host.asks)
    panel.send("process", "整理", "polish", seq=9)
    assert "core-tools-text-local" in panel.receive("error")[0][1]
    server.ollama = True
    panel.send("process", "整理", "polish", seq=10)
    assert panel.receive("result")[0][1] == "本机 整理" and len(host.asks) == asked
    host.call("model", {"task": "", "value": {"provider": "default1", "model": "fixture"}})
    for removed in ("words", "importWords", "exportWords", "star", "lookup", "commands", "workflow", "runFlow", "generate", "makeImage", "leftHalf", "rightHalf", "restore", "windowSettings"):
        panel.send(removed)
        panel.receive("error")
    print("取消、失效的供应商、本机模型和已移除的动作通过")
    # 结果回到发起的会话。没有会话时由用户选
    speech = Client(host.data, "tool:voice")
    host.call("voice", target=TARGET)
    at = speech.receive("show")[1][1]
    speech.send("draft", "原会话", seq=1, ver=1, project=at)
    speech.receive("queued")
    assert host.draft() == {"text": "原会话", "target": TARGET}
    host.call("voice", target={**TARGET, "project": 711, "thread": 29})
    assert speech.receive("show")[1][1] != at
    speech.send("draft", "旧会话", seq=2, ver=2, project=at)
    speech.receive("queued")
    assert host.draft() == {"text": "旧会话"}
    host.call("voice")
    assert speech.receive("show")[1][1] == 0
    print("语音草稿放回原来的会话，换了目标就由用户选，通过")
    for c in (speech, panel, desk):
        c.close()


def store(host, path, server):
    """笔记和剪贴板"""
    desk = Client(host.data, "tool:desk")
    notes = Client(host.data, "tool:notes")
    host.call("saveNote", {"text": "从 RCode 选中的一段"})
    assert host.toast()["tone"] == "success"
    assert entries(notes, "notes", "选中的一段")[0]["body"] == "从 RCode 选中的一段"
    notes.send("saveNote", "第一版\n中文 🎉", "测试标题")
    saved, version = notes.receive("saved")
    item = entries(notes, "notes", "中文")[0]
    assert saved[2] == item["id"] and version[4] == int(item["time"])
    for i in range(2):
        notes.send("saveNote", "第二版", "标题", item["id"], ver=int(item["time"]))
        notes.receive("saved" if i == 0 else "error")
    versions = entries(notes, "versions", item["id"])
    assert len(versions) == 1 and versions[0]["body"] == "第一版\n中文 🎉"
    for op, filt in (("trashNote", 1), ("restoreNote", 0)):
        notes.send(op, item["id"])
        notes.receive("saved")
        assert entries(notes, "notes", "第二版", i1=filt)[0]["id"] == item["id"]
    clips = Client(host.data, "tool:clipboard")
    for _ in range(2):
        desk.send("clipText", "文字片段", "com.example.fixture")
    desk.done()
    wait_until(lambda: len(entries(clips, "clipboard", "文字")) == 1)
    folder = host.data / "data"
    db = folder / "notes.sqlite"
    source = path / "old-notes.sqlite"
    with sqlite3.connect(db) as origin, sqlite3.connect(source) as copy:
        origin.backup(copy)
        copy.execute("delete from notes where body like '从 RCode%'")
        copy.execute("update note_revisions set note_id='old-id'")
        copy.execute("update notes set id='old-id'")
    previous = source.read_bytes()
    for _ in range(2):
        notes.send("importNotes", str(source))
        notes.receive("saved")
    assert source.read_bytes() == previous
    with sqlite3.connect(db) as c:
        assert c.execute("select count(*) from notes").fetchone()[0] == 3
        assert c.execute("select count(*) from note_revisions").fetchone()[0] == 2
    with sqlite3.connect(folder / "backup-c99" / db.name) as c:
        assert c.execute("pragma integrity_check").fetchone() == ("ok",)
    print("笔记版本、并发保护、回收站、剪贴板、备份和只读重复导入通过")
    note_body = "## 决定\n优先离线处理，保留原始图片。\n\n## 核对清单\n- [x] 读取现有资料\n- [ ] 对照导出的 Markdown"
    notes.send("saveNote", note_body, "工具箱测试记录", None, json.dumps(["计划", "RCode"]), i1=1)
    notes.receive("saved")
    notes.send("notes", "", "tag", "计划")
    listed = notes.receive("entries")[0]
    selected = json.loads(listed[1])
    assert len(selected) == 1 and selected[0]["kind"] == "screenshot"
    assert any(x["scope"] == "tag" and x["value"] == "计划" and x["count"] == 1 for x in json.loads(listed[3]))
    notes.send("saveNote", note_body + "!", selected[0]["title"], selected[0]["id"], ver=int(selected[0]["time"]))
    changed, version = notes.receive("saved")
    notes.send("saveNote", note_body, selected[0]["title"], changed[2], ver=version[4])
    notes.receive("saved")
    notes.send("pinNote", selected[0]["id"])
    notes.receive("saved")
    restored = entries(notes, "notes", "", "pin")[0]
    assert restored["body"] == restored["original"] == note_body
    paths = json.dumps(["/tmp/example.md", "/tmp/checklist.png"])
    picture = (root / "tests/unit/data/images/t.png").read_bytes()
    for _ in range(2):
        desk.send("clipImage", "image", "com.example.fixture", None, picture)
        desk.send("clipFiles", paths, "com.example.fixture")
    desk.done()
    wait_until(lambda: len(entries(clips, "clipboard", "", "type", "files")) == 1)
    got = entries(clips, "clipboard", "", "type", "image")
    assert len(got) == 1 and Path(got[0]["image"]).read_bytes() == picture
    assert len(list((folder / "clipboard-images").glob("*.png"))) == 1
    clips.send("clipPreview", got[0]["image"])
    assert clips.receive("clipPreview")[1][6] > 0
    assert entries(clips, "clipboard", "", "type", "files")[0]["files"] == paths
    desk.send("clipText", "https://example.com", "com.apple.Safari")
    snippet = entries(clips, "clipboard", "文字片段")[0]
    clips.send("snippet", snippet["id"], "常用回复", "reply42")
    clips.receive("saved")
    assert entries(clips, "clipboard", "REPLY42", "app", "com.example.fixture")[0]["alias"] == "reply42"
    assert not entries(clips, "clipboard", "REPLY42", "app", "com.apple.Safari")
    for op, key, value in (("clipPause", "toolbox.clipboard", False), ("clipView", "toolbox.clipList", True)):
        for flag in (1, 0):
            clips.send(op, i1=flag)
            prefs = json.loads(clips.receive("prefs")[0][1])
            assert prefs[key] == (value if flag else not value)
    desk.send("clipText", "已固定", "com.example.fixture")
    wait_until(lambda: entries(clips, "clipboard", "已固定"))
    clips.send("pinClip", entries(clips, "clipboard", "已固定")[0]["id"])
    clips.receive("saved")
    desk.send("clipText", "过期样本", "com.example.fixture")
    wait_until(lambda: len(entries(clips, "clipboard", "过期样本")) == 1)
    with sqlite3.connect(folder / "clipboard.sqlite") as c:
        c.execute("update clipboard_items set date=0 where text in ('文字片段','过期样本','已固定')")
    desk.send("clipText", "新增记录", "com.example.fixture")
    wait_until(lambda: not entries(clips, "clipboard", "过期样本"))
    assert entries(clips, "clipboard", "", "snippets")[0]["title"] == "常用回复"
    assert len(entries(clips, "clipboard", "已固定", i1=1)) == 1
    print("笔记标签与来源、图片及多文件剪贴板、重复采集、片段和保留策略通过")
    notes.send("exportNotes", str(path), "md")
    output = Path(notes.receive("exported")[0][1])
    sample = next(output.glob("*工具箱测试记录.md"))
    assert sample.read_text().endswith(note_body)
    assert json.loads(next(s[6:] for s in sample.read_text().splitlines() if s.startswith("tags: "))) == ["计划", "RCode"]
    plain = path / "note.md"
    plain.write_text("# 导入测试标题\nMarkdown body")
    notes.send("importMarkdown", json.dumps([str(sample), str(plain), str(folder / "notes.sqlite")]))
    saved, fields = notes.receive("saved")
    assert fields[6:8] == (2, 1), fields
    match = entries(notes, "notes", "工具箱测试记录", "kind", "import")
    assert len(match) == 1 and match[0]["body"] == note_body and json.loads(match[0]["tags"]) == ["计划", "RCode"], match
    assert entries(notes, "notes", "Markdown body")[0]["title"] == "导入测试标题"
    print("批量笔记往返保留正文和标签通过")
    for c in (notes, clips, desk):
        c.close()


def recording(path, name="sample.wav"):
    wav = path / "toolbox/data/recordings" / name
    wav.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(wav), "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(16000)
        f.writeframes(bytes(3200))
    return wav


def voice(host, path, server):
    """在线语音识别、整理和转写历史"""
    host.call("model", {"task": "voice", "value": {"provider": "test-voice", "model": "voice-fixture"}})
    speech = Client(host.data, "tool:voice")
    assert json.loads(speech.prefs[0][1])["toolbox.whisperAPI"]
    stamp = speech.prefs[1][4]
    wav = recording(path)
    speech.send("transcribe", str(wav), "whisperAPI", ver=stamp, seq=1)
    assert speech.receive("transcript")[0][1] == "测试转写"
    host.call("model", {"task": "voice", "value": {"provider": "test-other", "model": "voice-fixture"}})
    speech.send("transcribe", str(wav), "whisperAPI", ver=stamp, seq=2)
    speech.receive("error")
    assert server.audio == 1
    speech.close()
    host.call("model", {"task": "voice", "value": {"provider": "chat-audio", "model": "chat-audio"}})
    speech = Client(host.data, "tool:voice")
    assert json.loads(speech.prefs[0][1])["toolbox.audioChat"]
    speech.send("transcribe", str(wav), "whisperAPI", ver=speech.prefs[1][4], seq=3)
    assert speech.receive("transcript")[0][1] == "多模态识别"
    speech.close()
    host.call("style", {"value": "formal"})
    host.call("app", {"value": "com.example.fixture"})
    host.call("app-style", {"app": "com.example.fixture", "value": "bullets"})
    speech = Client(host.data, "tool:voice")
    speech.send("polishVoice", "修改", "选中的原文", ver=speech.prefs[1][4], seq=4)
    speech.receive("error")
    assert not host.asks
    speech.send("polishVoice", "会议安排", None, "com.example.fixture", ver=speech.prefs[1][4], seq=5)
    assert "会议安排" in speech.receive("result")[0][1]
    host.call("set", {"key": "toolbox.editSelection", "value": True})
    options, fields = speech.receive("prefs")
    assert json.loads(options[1])["toolbox.editSelection"]
    speech.send("polishVoice", "改成问句", "今天开会", ver=fields[4], seq=6)
    edited = speech.receive("result")[0][1]
    assert "今天开会" in edited and "改成问句" in edited
    speech.close()
    print("应用润色规则、口述改写和关闭后禁止传送选区通过")
    history = Client(host.data, "tool:history")
    rows = entries(history, "history", "测试转写")
    assert len(rows) == 1 and rows[0]["source"] == str(wav)
    failed = entries(history, "history", "", i1=1)
    assert len(failed) == 1 and failed[0]["source"] == str(wav)
    speech = Client(host.data, "tool:voice")
    history.send("reviewAudio", failed[0]["source"])
    assert speech.receive("show")[0][3] == str(wav)
    assert server.audio == 2
    history.send("reviewAudio", str(host.data / "settings.json"))
    history.receive("error")
    speech.close()
    history.close()
    print("语音表单、模型与切换供应商后阻止旧录音上传通过")


# ---- 窗口。自测里它们不显示，把画面存进 $YCODE_SHOT_DIR ----

def windows(host, path, server):
    for op in ("notes", "clipboard", "translate", "voice", "record", "history"):
        host.call(op, {"text": "hello"} if op == "translate" else None)
    for op in ("notes", "clipboard", "translate", "voice", "record", "history"):
        shot = path / (op + ".png")
        wait_until(lambda: png(shot), 20)
        assert shot.stat().st_size > 4500, (op, shot.stat().st_size)
        keep(shot)
    assert dimensions(path / "translate.png") == (390, 140)
    host.tell("notifications/rcode/selection", {"text": "selection example"})
    wait_until(lambda: png(path / "selection.png"))
    cap = Client(host.data, "tool:capture")
    cap.send("permissions")
    assert host.opened.get(timeout=6) == "settings"
    cap.close()
    keep(path / "selection.png")
    print("六个窗口、划词条和打开设置页通过")


def picture(path):
    """一张有文字的图，当作屏幕"""
    out = path / "words.png"
    subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "color=c=0xf7f8f9:s=700x360", "-frames:v", "1", str(out)], check=True)
    script = f"""ObjC.import('AppKit');
    const image = $.NSImage.alloc.initWithContentsOfFile('{out}'), rep = $.NSBitmapImageRep.alloc.initWithData(image.TIFFRepresentation);
    $.NSGraphicsContext.setCurrentContext($.NSGraphicsContext.graphicsContextWithBitmapImageRep(rep));
    const style = $.NSDictionary.dictionaryWithObjectForKey($.NSFont.systemFontOfSize(34), $.NSFontAttributeName);
    $('Hello from RCode').drawAtPointWithAttributes($.NSMakePoint(40, 260), style);
    $('hello toolbox window').drawAtPointWithAttributes($.NSMakePoint(40, 160), style);
    $.NSGraphicsContext.currentContext.flushGraphics;
    rep.representationUsingTypeProperties($.NSBitmapImageFileTypePNG, $.NSDictionary.dictionary).writeToFileAtomically('{out}', true);"""
    subprocess.run(["osascript", "-l", "JavaScript", "-e", script], check=True, capture_output=True)
    return out


def desktop(source, out, inner):
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", str(source), "-vf",
                    f"scale={inner}:force_original_aspect_ratio=decrease,pad=990:680:(ow-iw)/2:(oh-ih)/2:color=0x34363c",
                    "-frames:v", "1", str(out)], check=True)


def images(host, path, server):
    """截图成品：遮挡、标注、美化、取字、拼图"""
    cap = Client(host.data, "tool:capture")
    cap.sock.settimeout(25)
    captures = host.data / "data/captures"
    captures.mkdir(parents=True, exist_ok=True)
    src = captures / "source.png"
    shutil.copy(picture(path), src)
    original = src.read_bytes()
    cap.send("render", str(src), "[]", "ocr", seq=1)
    raw = cap.receive("rendered")[0][3]
    assert raw and "hello" in raw.lower(), raw
    cap.send("render", str(src), "[[0,0,10000,10000,1]]", "ocr", seq=2)
    masked = cap.receive("rendered")[0]
    assert masked[3] is None and masked[1] != str(src)
    assert src.read_bytes() == original
    cap.send("draft", None, masked[1], ver=10)
    cap.receive("queued")
    assert host.draft() == {"files": [masked[1]]} and Path(masked[1]).read_bytes() != original
    cap.send("draft", None, str(host.data / "settings.json"), ver=11)
    cap.receive("error")
    cap.send("render", str(src), "[[-1,0,10000,10000,1]]", "draft", seq=3)
    cap.receive("error")
    labels = [
        [500,1500,3500,3500,0],[3800,1300,5400,4100,2],[800,7000,3000,7000,3],
        [9000,7000,5800,5300,4],[3200,8000,5700,8000,5,2,4,"",[[4300,7400],[5100,8900]]],
        [100,4200,5500,4500,6,1,6,"",[]],[7200,1000,9400,3000,7,0,4,"",[]],
        [4200,6000,4200,6000,8,3,4,"示例 A",[]],[8300,7700,8300,7700,9,0,4,"1",[]]]
    cap.send("render", str(src), json.dumps(labels), "save", seq=4)
    edited = Path(cap.receive("rendered")[0][1])
    assert edited != src and edited.read_bytes() != original
    shutil.copy(edited, path / "annotated.png")
    cap.send("render", str(src), "[[0,0,100,100,9,10,3,0,[]]]", "copy", seq=5)
    cap.receive("error")
    decorated = {"marks": [[500,500,9500,9500,7,2,3,"",[],1,1]], "frame": [4,48,12,30,100]}
    cap.send("render", str(src), json.dumps(decorated), "save", seq=7)
    framed = Path(cap.receive("rendered")[0][1])
    assert dimensions(framed) == tuple(k + 96 for k in dimensions(src))
    shutil.copy(framed, path / "framed.png")
    decorated["frame"][1] = 5000
    cap.send("render", str(src), json.dumps(decorated), "save", seq=8)
    cap.receive("error")
    clip = Client(host.data, "tool:clipboard")
    cap.send("captureHistory", masked[1])
    wait_until(lambda: len(entries(clip, "clipboard", "", "type", "image")) == 1)
    copied = entries(clip, "clipboard", "", "type", "image")
    assert Path(copied[0]["image"]).read_bytes() == Path(masked[1]).read_bytes()
    clip.send("editClip", copied[0]["image"])
    opened = cap.receive("show")[0][3]
    assert opened != copied[0]["image"] and Path(opened).read_bytes() == Path(masked[1]).read_bytes()
    cap.send("captureHistory", str(src))
    wait_until(lambda: len(entries(clip, "clipboard", "", "type", "image")) == 2)
    pair = [v["image"] for v in entries(clip, "clipboard", "", "type", "image")]
    w, h = dimensions(src)
    for arrangement, expected in [(0, (w+32, h*2+48)), (1, (w*2+48, h+32)), (2, (w*2+48, h+32))]:
        clip.send("stitch", json.dumps(pair), i1=arrangement, i2=16, i3=2)
        assert dimensions(cap.receive("show")[0][3]) == expected
    clip.send("stitch", json.dumps([str(src), pair[0]]), i1=0, i2=16, i3=2)
    clip.receive("error")
    clip.send("editClip", str(src))
    clip.receive("error")
    clip.close()
    print("美化导出、非法边距拒绝、遮挡截图进入历史、再次编辑、三种拼图和拒绝库外路径通过")
    cap.send("ocrText", raw)
    wait_until(lambda: png(path / "ocr.png"), 20)
    cap.close()
    before = set(captures.glob("*.png"))
    desktop(edited, path / "desktop.png", "940:600")
    Client(host.data, "tool:desk").send("testImage", i1=1)
    wait_until(lambda: png(path / "capture.png"), 25)

    def cropped():
        expected = (792, 476)
        for item in set(captures.glob("*.png")) - before:
            if png(item) and dimensions(item) == expected:
                shutil.copy(item, path / "crop.png")
                pixels = subprocess.check_output(["ffmpeg", "-v", "error", "-i", str(item), "-pix_fmt", "rgb24", "-f", "rawvideo", "-"])

                def color(x, y):
                    i = 3 * (y * expected[0] + x)
                    return tuple(pixels[i:i+3])
                # 两行文字先复制、改色、放大、拖动，再撤销和重做。导出不应包含选中框。
                red, blue = color(448, 59), color(516, 190)
                assert red[0] > 200 and red[1] < 110 and blue[0] < 105 and blue[2] > 210, (red, blue)
                return True
        return False
    keep(path / "ocr.png", path / "framed.png", path / "annotated.png")
    wait_until(cropped, 25)
    keep(path / "capture.png", path / "crop.png")
    print("冻结选区缩放、文字标注的复制、改色、拖动、撤销重做和成品像素核对通过")


def capture(host, path, server):
    """截图窗口里的整套操作，图片放进发起它的会话"""
    desktop(picture(path), path / "desktop.png", "840:400")
    host.call("model", {"task": "translate", "value": {"provider": "translate1", "model": "fixture"}})
    desk = Client(host.data, "tool:desk")
    desk.send("testImage", i1=1)
    stages = ["frame-kept", "mark-kept", "style-closed", "ocr-kept", "ocr", "translate-kept", "translate", "ask-kept"]
    draft = host.draft(40)
    assert "target" not in draft and dimensions(draft["files"][0]) == (792, 476), draft
    wait_until(lambda: png(path / "capture.png") and all(png(path / (s + ".png")) for s in stages), 40)
    assert len(host.asks) == 1 and "hello" in host.asks[0][3].lower(), host.asks
    assert dimensions(path / "ocr-kept.png")[0] > 700
    assert dimensions(path / "translate.png")[0] == 390
    keep(*[path / (s + ".png") for s in ["capture", *stages]])
    desk.close()
    print("连续美化、标注样式、手动收起、取字与翻译窗口、问 AI 的原图交接和截图保留通过")


def translation(host, path, server):
    panel = Client(host.data, "tool:translate")
    host.call("sources", {"value": "at:tr-deepl"})
    host.call("sources", {"value": "ai"})
    for i, service in enumerate(TRANSLATORS):
        if i:
            host.call("sources", {"value": "at:tr-" + service})
        for manual in (False, True):
            text = ("manual " if manual else "") + "fixture 你好 + & $ ? 1234567890 𠮷"
            panel.send("process", text, "translate", seq=i*2+1+manual, i2=2 if manual else 0)
            reply, _ = panel.receive("result")
            assert reply[1] == service, (reply, service)
    panel.close()
    print("七种专用翻译的自动识别、手动原文语言、目标语言、签名和响应解析通过")


def realtime(host, path, server):
    import toolbox_realtime
    toolbox_realtime.check(lambda name: Client(host.data, name), host)


def say(path):
    sample = path / "toolbox/data/recordings/test.wav"
    if not sample.exists():
        sample.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(["say", "-v", "Tingting", "-o", path / "sample.aiff", SAMPLE], check=True)
        subprocess.run(["afconvert", "-f", "WAVE", "-d", "LEI16@16000", "-c", "1", path / "sample.aiff", sample], check=True)
    return sample


def download(host, path, server):
    storage = path / "toolbox/data"
    host.call("model", {"task": "voice", "value": "funASR"})
    if not server.again:
        assert not (storage / "LocalModels").exists()
        host.call("model-get")
        host.call("model-get")
        wait_until((storage / "LocalModels/funASR/prepared.json").exists, 600)
        assert len([p for p in (storage / "LocalRuntimes").rglob("*") if p.is_file() and not p.is_symlink()]) == 3
        assert len(list((storage / "LocalModels").rglob("model.int8.onnx"))) == 1
    panel = Client(host.data, "tool:voice")
    panel.sock.settimeout(120)
    panel.send("transcribe", str(say(path)), seq=8)
    data, f = panel.receive("transcript")
    assert f[3] == 8 and "语音输入" in data[1]
    print("断网重启后识别" if server.again else "下载后识别", data[1], flush=True)
    panel.close()


def whisper(host, path, server):
    source = Path(server.source).resolve()
    key = "whisperLocalLarge" if source.name == "whisperkit-large-v3" else "whisperLocal"
    storage = path / "toolbox/data"
    host.call("model", {"task": "voice", "value": key})
    if not server.again:
        Client(host.data, "tool:desk").send("testImport", str(source))
        wait_until((storage / "LocalModels" / key / "prepared.json").exists, 160)
        assert not (storage / "LocalRuntimes").exists()
    panel = Client(host.data, "tool:voice")
    panel.sock.settimeout(200)
    panel.send("transcribe", str(say(path)), seq=9)
    raw, f = panel.receive("transcript")
    print(source.name, "断网重启后识别" if server.again else "断网导入后识别", raw[1], flush=True)
    assert f[3] == 9 and ("语音" in raw[1] or "語音" in raw[1])
    panel.close()


def one(name, exe, out):
    """一项测试：自己的目录、服务和工具箱"""
    name, _, source = name.partition("=")
    dark, scene = name.endswith("-dark"), name.removesuffix("-dark")
    with tempfile.TemporaryDirectory(dir="/tmp", prefix="rcode-tools-") as tmp, ThreadingHTTPServer(("127.0.0.1", 0), Speech) as server:
        path = Path(tmp)
        server.audio, server.ollama, server.source, server.again = 0, False, source, False
        threading.Thread(target=server.serve_forever, daemon=True).start()
        at = f"http://127.0.0.1:{server.server_port}"
        fields = lambda i, type, wire, **more: {"id": i, "name": i, "type": type, "wire": wire, "key": "fixture-secret", "models": ["fixture"], **more}
        providers = [fields(i, "text", "chat", url=f"{at}/{i}/v1", api="openai") for i in ("translate1", "default1")]
        providers += [fields(i, "speech", "tools.whisperAPI", url=at + "/voice/v1", models=["voice-fixture"]) for i in ("test-voice", "test-other")]
        providers += [fields("chat-audio", "speech", "tools.multimodalLLM", url=at + "/audio/v1", models=["chat-audio"])]
        providers += [fields("tr-" + s, "translation", "translate." + s, url="", key=key, models=[]) for s, key in TRANSLATORS.items()]
        env = dict(PATH=os.environ["PATH"], HOME=tmp, YCODE_SELFTEST=tmp, YCODE_SHOT_DIR=tmp, YCODE_TRASH_DIR=str(path / "trash"), RCODE_PANEL_PROBE="1",
                   RCODE_C99_FIXTURE=str(path / "desktop.png"), RCODE_TOOLS_OLLAMA=at + "/ollama", USER=os.environ["USER"], LANG="en_US.UTF-8")
        if dark:
            env["YCODE_DARK"] = "1"
        if scene in ("capture", "ask"):
            env["RCODE_PANEL_PROBE"] = "capture-ask" if scene == "ask" else "capture"
        websocket, prefix = None, ()
        if scene == "realtime":
            import toolbox_realtime
            websocket = toolbox_realtime.start(env, providers)
        if scene == "translation":
            mock = path / "curl"
            mock.write_text("#!/bin/sh\nexec " + sys.executable + " " + str(root / "tests/toolbox_translate.py") + ' "$@"\n')
            mock.chmod(0o700)
            env["YCODE_TEST_BIN"] = tmp
            prefix = OFFLINE
        run = {"ask": capture}.get(scene) or globals()[scene]
        for again in ((False, True) if scene in ("download", "whisper") else (False,)):
            server.again = again
            host = Host(str(exe), path / "toolbox", env, providers, model, prefix=OFFLINE if again or scene == "whisper" else prefix)
            try:
                run(host, path, server)
                host.stop()
            except BaseException:
                out.append((path / "log").read_text()[-3000:])
                host.p.kill()
                raise
        log = (path / "log").read_bytes()
        assert b"fixture-secret" not in log
        assert b"runtime error:" not in log and b"ERROR: AddressSanitizer" not in log, log[-3000:].decode()
        assert (path / "toolbox/settings.json").exists() is False or b"fixture-secret" not in (path / "toolbox/settings.json").read_bytes()
        if websocket:
            websocket.shutdown()
        server.shutdown()


def main():
    words = sys.argv[1:]
    exe = Path(words.pop(0)).resolve() if words and "/" in words[0] and "=" not in words[0] else root / "build-dev/debug/toolbox/bin/RCodeToolbox"
    assert exe.exists(), exe
    names = words or DEFAULT
    if not words and not importlib.util.find_spec("websockets"):
        print("没有 Python 的 websockets，跳过实时语音")
        names = [n for n in names if n != "realtime"]
    if len(names) == 1:
        out = []
        try:
            one(names[0], exe, out)
        finally:
            print(*out)
        return 0
    failed = []

    def separate(name):      # 各开一个进程，输出不混在一起
        started = time.monotonic()
        r = subprocess.run([sys.executable, __file__, str(exe), name], capture_output=True, text=True)
        print(f"== {name}  {'通过' if not r.returncode else '失败'}  {time.monotonic() - started:.0f} 秒\n{r.stdout.strip()}", flush=True)
        if r.returncode:
            print(r.stderr.strip()[-2500:], flush=True)
            failed.append(name)
    with ThreadPoolExecutor(4) as pool:
        list(pool.map(separate, names))
    print("没有通过：" + "、".join(failed) if failed else "工具箱测试全部通过")
    return bool(failed)


if __name__ == "__main__":
    sys.exit(main())
