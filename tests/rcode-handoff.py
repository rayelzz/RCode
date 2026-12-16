"""启动独立后台，通过真实客户端协议验证跨供应商交接。两个 CLI 均为本地模拟。"""
import json
import os
from pathlib import Path
import runpy
import sqlite3
import subprocess
import sys
import tempfile

tests = Path(__file__).resolve().parent
fixture = runpy.run_path(str(tests / "rcode-c99.py"))


def wait_turn(client, thread):
    while True:
        values, fields = client.receive(kind="EV_STATUS")
        if fields[2] == thread:
            assert fields[6] != 3, values
            if fields[6] == 0:
                return


def run(mode, folder):
    data = folder / "data"
    data.mkdir()
    project = folder / "project"
    project.mkdir()
    agents = [dict(id="test-" + name, name=name, driver=name, command=sys.executable,
                   args=["-I", str(tests / ("mock_" + name + ".py"))], env={"YCODE_TEST_HANDOFF": mode})
              for name in ("codex", "claude")]
    (data / "agents.json").write_text(json.dumps(agents))
    answer = "请按以下规则实施。\n" + "保持原有设置。\n" * 500 + "最后一条约束是保留旧路径。"
    (data / "plan.txt").write_text(answer)
    env = dict(PATH=os.environ["PATH"], HOME=str(folder), RCODE_DATA_DIR=str(data), YCODE_NO_TRAY="1",
               SHELL="/bin/sh", YCODE_SELFTEST=str(project), USER=os.environ["USER"], LANG="en_US.UTF-8")
    process = subprocess.Popen([fixture["exe"], "--core"], env=env)
    try:
        fixture["wait_until"](lambda: (data / "run/core.sock").exists())
        client = fixture["Client"](data, "local")
        client.send(str(project), kind="CMD_ADD_PROJECT")
        project_id = client.receive(kind="EV_PROJECT")[1][1]
        client.send("test-codex", "handoff-plan", kind="CMD_NEW_THREAD", project=project_id)
        thread = client.receive(kind="EV_THREAD")[1][2]
        wait_turn(client, thread)
        for agent, question in [("test-claude", "按方案实施"), ("test-codex", "检查改动")]:
            client.send(agent, kind="CMD_SET_AGENT", thread=thread)
            client.send(question, kind="CMD_PROMPT", thread=thread)
            wait_turn(client, thread)
        sent = (data / "mock-claude-prompt.txt").read_text()
        assert "handoff-plan" in sent and answer in sent and sent.endswith("按方案实施")
        log = [json.loads(line) for line in (data / "requests.jsonl").read_text().splitlines()]
        opening = {"full": ["thread/start"], "lost": ["thread/resume", "thread/start"]}.get(mode, ["thread/resume"])
        assert [op for op, _ in log] == ["thread/start", "turn/start", *opening, "thread/inject_items", "turn/start"]
        history = [(m["role"], m["content"][0]["text"]) for m in log[-2][1]]
        assert any(role == "user" and "按方案实施" in text for role, text in history)
        assert any(role == "assistant" and "Done." in text for role, text in history)
        assert not any("检查改动" in text for _, text in history)
        assert any(answer in text for _, text in history) == (mode in ("full", "lost"))
        prompt = log[-1][1][0]["text"]
        assert prompt.endswith("检查改动") and ("按方案实施" in prompt) == (mode == "legacy")
        client.send(kind="CMD_QUIT")
        process.wait(timeout=10)
        client.sock.close()
        # 关闭后台后核对两次交接的方向和当轮模型，纯文字回复也要保存。
        with sqlite3.connect((data / "state.sqlite").as_uri() + "?mode=ro", uri=True) as db:
            turns = [json.loads(raw or "{}") for (raw,) in db.execute(
                "SELECT detail FROM items WHERE thread_id=? AND kind=1 ORDER BY seq", (thread,))]
        assert len(turns) == 3 and "handoffAgent" not in turns[0]
        for i, (source, target) in enumerate([("codex", "claude"), ("claude", "codex")], 1):
            assert turns[i]["handoffAgent"] == "test-" + source and turns[i]["workAgent"] == "test-" + target
            assert turns[i]["handoffModel"] == turns[i-1]["workModel"]
            assert turns[i]["handoffLabel"] == turns[i-1]["workLabel"]
        print("交接验证通过", mode)
    finally:
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=10)


if __name__ == "__main__":
    for scenario in ("normal", "full", "legacy", "lost"):
        with tempfile.TemporaryDirectory(dir="/tmp", prefix="rcode-handoff-") as tmp:
            run(scenario, Path(tmp))
