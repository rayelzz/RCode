"""插件请模型回答一次（sampling/createMessage），验证三种供应商协议的地址、请求体和鉴权，以及密钥不外流。只监听本机。"""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import json
import os
import sys
import tempfile
import threading

from core_client import core, wait_until

ADD, CONFIRM, RUN = 1, 3, 11      # YC_PLUGIN_*
KEY = "fixture-key"
PROVIDERS = [("anthropic", "claude-code", "", "/v1/messages"), ("chat", "codex-cli", "chat", "/v1/chat/completions"),
             ("responses", "codex-cli", "responses", "/v1/responses"), ("broken", "codex-cli", "chat", "/v1/chat/completions")]
PROGRAM = r'''
import json, os, sys
def send(m): print(json.dumps({"jsonrpc": "2.0", **m}), flush=True)
def said(m):
    with open(os.environ["RCODE_PLUGIN_DATA"] + "/said", "a") as f: f.write(json.dumps(m) + "\n")
def model(id, provider):
    send({"id": id, "method": "sampling/createMessage", "params": {"systemPrompt": "Repeat it.", "maxTokens": 64,
          "messages": [{"role": "user", "content": {"type": "text", "text": "ask " + provider}}],
          "_meta": {"rcode/model": {"provider": provider, "model": "fixture-text"}}}})
for line in sys.stdin:
    m = json.loads(line)
    method = m.get("method")
    if method == "initialize": send({"id": m["id"], "result": {"protocolVersion": "2025-06-18", "capabilities": {"tools": {}}, "serverInfo": {"name": "t", "version": "1"}}})
    elif method == "tools/list": send({"id": m["id"], "result": {"tools": [{"name": "ask", "inputSchema": {"type": "object"}}]}})
    elif method == "tools/call":
        send({"id": m["id"], "result": {"content": []}})
        for name in m["params"]["arguments"]["names"]: model(name, name)
        send({"id": "keys", "method": "rcode/providers", "params": {}})
    elif method is None: said(m)
    elif "id" in m: send({"id": m["id"], "result": {}})
'''


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def do_GET(self):      # 账号页会额外探测额度。测试端没有额度服务。
        self.send_error(404)

    def do_POST(self):
        payload = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        name = json.dumps(payload).split("ask ")[1].split('"')[0]
        self.server.seen.append((name, self.path, self.headers.get("x-api-key") or self.headers.get("Authorization"), payload))
        if name == "broken":
            return self.send_error(500)
        text = "answer to " + name
        reply = {"anthropic": {"content": [{"type": "text", "text": text}]}, "chat": {"choices": [{"message": {"content": text}}]},
                 "responses": {"output": [{"type": "message", "content": [{"type": "output_text", "text": text}]}]}}[name]
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.end_headers()
        self.wfile.write(json.dumps(reply).encode())


with tempfile.TemporaryDirectory(prefix="rcode-ask-", dir="/tmp") as tmp, ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
    server.seen = []
    threading.Thread(target=server.serve_forever, daemon=True).start()
    root = Path(tmp)
    data, plugin = root / "data", root / "ask"
    data.mkdir()
    plugin.mkdir()
    at = f"http://127.0.0.1:{server.server_port}/v1"
    (data / "agents.json").write_text(json.dumps([dict(id=i, name=i, base=base, wire=wire, url=at, key=KEY, models=["fixture-text"], quota={"source": "off"})
                                                  for i, base, wire, _ in PROVIDERS]))
    (plugin / "main.py").write_text(PROGRAM)
    (plugin / "rcode-plugin.json").write_text(json.dumps({
        "schema": 1, "id": "acme/ask", "version": "1.0.0", "name": "Ask", "license": "MIT", "contributes": {"commands": [{"id": "ask", "title": "Ask"}]},
        "program": {"command": sys.executable, "args": ["-I", "${pluginDir}/main.py"], "uses": ["ai"]}}))
    env = dict(HOME=tmp, PATH="/usr/bin:/bin", TERM="xterm", SHELL="/bin/sh", RCODE_NO_TRAY="1", RCODE_PROBE="off", RCODE_SELFTEST=tmp)
    with open(root / "log", "wb") as log, core(data, env, stdout=log, stderr=log) as client:
        client.send(str(plugin), kind="CMD_PLUGIN", i1=ADD, i2=1)      # 文件夹就地使用
        token, about = client.receive("EV_PLUGIN_STAGED")[0][:2]
        assert KEY not in about and "uses\tai\n" in json.loads(about)["rights"], about
        client.send(token, kind="CMD_PLUGIN", i1=CONFIRM)
        client.receive("EV_PLUGIN_COMMANDS")
        client.send("acme/ask", "ask", json.dumps({"names": [i for i, *_ in PROVIDERS] + ["nobody"]}), kind="CMD_PLUGIN", i1=RUN)
        said = data / "plugins/data/acme.ask/said"
        wait_until(lambda: said.exists() and said.read_text().count("\n") == len(PROVIDERS) + 2, 20)
        answers = {m["id"]: m for m in map(json.loads, said.read_text().splitlines())}
        listed = client.resource("RK_PLUGINS")
    for name, _, _, path in PROVIDERS:
        if name != "broken":
            assert answers[name]["result"]["content"]["text"] == "answer to " + name and answers[name]["result"]["model"] == "fixture-text", answers[name]
        got = [x for x in server.seen if x[0] == name]
        assert len(got) == 1 and got[0][1] == path and got[0][3]["model"] == "fixture-text", got
        assert got[0][2] == (KEY if name == "anthropic" else "Bearer " + KEY), got[0][2]
        assert "Repeat it." in json.dumps(got[0][3])
    # 失败、没有这个供应商、没有声明 providers：都是有原因的拒绝，不会一直没有回音
    assert all(answers[i]["error"]["message"] for i in ("broken", "nobody", "keys")), answers
    assert KEY not in json.dumps(answers) + json.dumps(listed) and KEY.encode() not in (root / "log").read_bytes()
    assert not [p for p in data.rglob("curl-*.cfg")], "带密钥的临时文件没有清掉"
    server.shutdown()
print("三种供应商协议、失败的说法和密钥保护通过")
