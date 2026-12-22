"""扮演 RCode 和工具窗口，测试工具箱（src/toolbox）。Host 启动它并经标准输入输出说 MCP，Client 是一个工具窗口。

不读取用户的账号和资料：数据目录、家目录都是临时的，供应商和模型在这里模拟。"""
from pathlib import Path
import json
import queue
import subprocess
import threading

from core_client import Wire, ids, unpack, wait_until


class Host:
    """RCode 的一方。models(provider, model, system, text) 给出模型的回答，None 是失败。"""

    def __init__(self, exe, data, env, providers=(), models=lambda *a: None, language="zh-CN", prefix=()):
        self.data, self.providers, self.models = Path(data), list(providers), models
        self.asks, self.cancelled, self.updated, self.provider_reads = [], [], [], 0
        self.drafts, self.toasts, self.opened = queue.Queue(), queue.Queue(), queue.Queue()
        self.answers, self.next, self.refuse_drafts = {}, 0, False
        self.write_lock, self.arrived = threading.Lock(), threading.Condition()
        self.log = open(self.data.parent / "log", "ab")
        env = dict(env, RCODE_PLUGIN_DATA=str(self.data))
        self.data.mkdir(parents=True, exist_ok=True)
        self.p = subprocess.Popen([*prefix, exe], env=env, cwd=self.data, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.log)
        threading.Thread(target=self.read, daemon=True).start()
        self.info = self.ask("initialize", {"protocolVersion": "2025-06-18", "clientInfo": {"name": "rcode", "version": "0"},
                             "capabilities": {"sampling": {}, "experimental": {"rcode": {"language": language, "theme": "light"}}}})
        self.tell("notifications/initialized")
        wait_until(lambda: self.provider_reads)

    def write(self, message):
        with self.write_lock:
            self.p.stdin.write(json.dumps({"jsonrpc": "2.0", **message}, ensure_ascii=False).encode() + b"\n")
            self.p.stdin.flush()

    def tell(self, method, params=None):
        self.write({"method": method, "params": params or {}})

    def ask(self, method, params=None, seconds=8, error=False):
        self.next += 1
        me = self.next
        self.write({"id": me, "method": method, "params": params or {}})
        with self.arrived:
            assert self.arrived.wait_for(lambda: me in self.answers or self.p.poll() is not None, seconds), (method, "没有回答")
            answer = self.answers.pop(me)
        assert ("error" in answer) == error, answer
        return answer["error" if error else "result"]

    def call(self, name, arguments=None, target=None):
        params = {"name": name, "arguments": arguments or {}}
        if target:
            params["_meta"] = {"rcode/target": target}
        return self.ask("tools/call", params)

    def page(self, panel="settings"):
        return json.loads(self.ask("resources/read", {"uri": "panel://" + panel})["contents"][0]["text"])

    def read(self):
        for line in self.p.stdout:
            m = json.loads(line)
            if "method" not in m:
                with self.arrived:
                    self.answers[m["id"]] = m
                    self.arrived.notify_all()
            elif "id" in m:
                threading.Thread(target=self.serve, args=(m,), daemon=True).start()
            elif m["method"] == "notifications/cancelled":
                self.cancelled.append(m["params"]["requestId"])
            elif m["method"] == "notifications/resources/updated":
                self.updated.append(m["params"]["uri"])
        with self.arrived:
            self.arrived.notify_all()

    def serve(self, m):
        method, params, result = m["method"], m.get("params") or {}, {}
        if method == "rcode/providers":
            result = {"providers": self.providers}
            self.provider_reads += 1
        elif method == "rcode/draft":
            if self.refuse_drafts:
                self.write({"id": m["id"], "error": {"code": -32000, "message": "full"}})
                return
            self.drafts.put(params)
        elif method == "rcode/toast":
            self.toasts.put(params)
        elif method == "rcode/open":
            self.opened.put(params["panel"])
        elif method == "sampling/createMessage":
            model = params.get("_meta", {}).get("rcode/model", {})
            text = params["messages"][-1]["content"]["text"]
            self.asks.append((model.get("provider"), model.get("model"), params["systemPrompt"], text))
            who = model.get("provider")
            reply = self.models(*self.asks[-1]) if not who or who in [p["id"] for p in self.providers] else None
            if reply is None:
                self.write({"id": m["id"], "error": {"code": -32000, "message": "failed"}})
                return
            result = {"role": "assistant", "model": "fixture", "content": {"type": "text", "text": reply}}
        try:
            self.write({"id": m["id"], "result": result})
        except (BrokenPipeError, ValueError):
            pass

    def draft(self, seconds=8):
        return self.drafts.get(timeout=seconds)

    def toast(self, seconds=8):
        return self.toasts.get(timeout=seconds)

    def stop(self):
        self.p.stdin.close()
        try:
            assert self.p.wait(timeout=10) == 0, self.p.returncode
        finally:
            self.p.kill()
            self.log.close()


class Client(Wire):
    """工具窗口。name 是 "tool:desk" 时代替主线程的监听（只在自测里有）。"""

    def __init__(self, data, name):
        super().__init__(data, name)
        if name != "tool:desk":
            self.prefs = self.receive("prefs")

    def send(self, *strings, kind="CMD_TOOLBOX", **fields):
        super().send(*strings, kind=kind, **fields)

    def receive(self, op=None, kind="EV_TOOLBOX"):
        while True:
            payload = self.next()
            values, fields = unpack(payload)
            assert fields[0] in [ids[i] for i in ("EV_TOOLBOX", "EV_PONG")], fields
            assert b"fixture-secret" not in payload, "窗口收到了密钥"
            if fields[0] != ids[kind]:
                continue
            if op and values[0] != op:
                if values[0] in ("status", "prefs"):
                    continue
                raise AssertionError((op, values[:2]))
            return values, fields

    def done(self):
        """之前发出去的都处理过了"""
        self.send(kind="CMD_PING")
        self.receive(kind="EV_PONG")

    def setting(self, key, value):
        self.send("testSet", key, None if value is None else json.dumps(value, ensure_ascii=False))
        self.done()
