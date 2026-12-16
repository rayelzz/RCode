"""验证工具箱实际使用的协议、请求体、档案与草稿交接。只监听本机。"""
import json
import os
from pathlib import Path
import subprocess
import tempfile
import threading
from http.server import BaseHTTPRequestHandler, HTTPServer

root = Path(__file__).resolve().parents[1]


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        # 账号页会额外探测额度。测试端没有额度服务。
        self.send_response(404)
        self.end_headers()

    def do_POST(self):
        payload = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        assert payload["model"] == "fixture-text"
        assert self.path == self.server.endpoint
        text = "RCODE-CHECK"
        if self.path == "/v1/messages":
            assert self.headers["x-api-key"] == "fixture-key"
            assert text in payload["messages"][0]["content"]
            reply = {"content": [{"type": "text", "text": text}]}
        else:
            assert self.headers["Authorization"] == "Bearer fixture-key"
            if self.path == "/v1/responses":
                assert text in payload["input"]
                reply = {"output": [{"type": "message", "content": [{"type": "output_text", "text": text}]}]}
            else:
                assert text in payload["messages"][-1]["content"]
                reply = {"choices": [{"message": {"content": text}}]}
        self.server.requests += 1
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.end_headers()
        self.wfile.write(json.dumps(reply).encode())


if __name__ == "__main__":
    with HTTPServer(("127.0.0.1", 0), Handler) as server:
        threading.Thread(target=server.serve_forever, daemon=True).start()
        for driver, wire, endpoint in [("claude", "", "messages"), ("codex", "chat", "chat/completions"),
                                       ("codex", "responses", "responses")]:
            server.requests = 0
            server.endpoint = "/v1/" + endpoint
            with tempfile.TemporaryDirectory(prefix="rcode-tools-") as out:
                subprocess.run(["bash", "tests/rcode-toolbox.sh"], cwd=root, check=True, timeout=80, env={
                    **os.environ, "RCODE_TEST_DRIVER": driver, "RCODE_TEST_WIRE": wire,
                    "RCODE_TEST_ENDPOINT": f"http://127.0.0.1:{server.server_port}/v1", "RCODE_TEST_OUTPUT": out,
                })
                assert server.requests == 1
                assert "fixture-key" not in (Path(out) / "rcode.log").read_text()
                assert not list((Path(out) / "data").glob("curl-*.cfg"))
        server.shutdown()
