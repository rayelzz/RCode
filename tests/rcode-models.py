"""隔离 DEV 后台，验证 ACP 首问、目录缓存、供应商开关和额度。"""
import json
import os
from pathlib import Path
import re
import runpy
import subprocess
import sys
import tempfile
from contextlib import contextmanager

api = runpy.run_path(str(Path(__file__).with_name("rcode-c99.py")))
assert api["identity"]["CFBundleIdentifier"] == "com.rayelzz.rcode.dev"
resources = re.findall(r"RK_[A-Z_0-9]+", api["header"].split("RK_NONE =", 1)[1].split("}", 1)[0])
wait = api["wait_until"]


def read(client, resource, path):
    code = resources.index(resource) + 1
    client.send(path, kind="CMD_SUB", i1=code, i3=0x100)
    while True:
        values, fields = client.receive(kind="EV_RES")
        if fields[6] == code and values[0] == path:
            assert fields[8] == 1
            return json.loads(values[-1])


@contextmanager
def core(probe):
    env = dict(HOME=str(root), PATH=str(root)+":/usr/bin:/bin", TERM="xterm",
               YCODE_SELFTEST=str(project), YCODE_NO_TRAY="1", RCODE_DATA_DIR=str(data), YCODE_PROBE=probe)
    p = subprocess.Popen([api["exe"], "--core"], env=env, cwd=root, stdin=subprocess.DEVNULL)
    try:
        wait(lambda: (data/"run/core.sock").exists() and (data/"run/core.pid").read_text().strip() == str(p.pid))
        c = api["Client"](data, "test-catalog")
        try:
            yield c
        finally:
            c.send(kind="CMD_QUIT")
            c.sock.close()
            p.wait(timeout=10)
    finally:
        if p.poll() is None:
            p.terminate()
            p.wait(timeout=10)


def switch(c, name, enabled):
    c.send(name, kind="CMD_AGENT_ACCOUNT", i1=5, i2=int(enabled))
    wait(lambda: c.agents()[name]["available"] == enabled)


with tempfile.TemporaryDirectory(prefix="rcode-models-",dir="/tmp") as tmp:
    root = Path(tmp)
    data, project = root/"data", root/"work"
    data.mkdir()
    project.mkdir()
    # 模拟 OMP 使用的思考档位标识，故意延迟配置回执。
    mock = Path(__file__).with_name("mock_acp.py").read_text()
    assert '"id": "thought_level"' in mock
    (root/"omp").write_text("#!"+sys.executable+"\n"+mock.replace('"id": "thought_level"', '"id": "thinking"'))
    (root/"omp").chmod(0o700)
    (root/"codex").symlink_to("/usr/bin/false")
    (data/"mock-acp-slowcfg").touch()
    logfile = data/"mock-acp-order.txt"
    provider = dict(id="test-api", name="API", base="codex-cli", url="http://127.0.0.1:1", key="fixture",
                    models=["one", "two"], quota={"source":"off"}, quota_cred="fixture-cred")
    config = data/"agents.json"
    config.write_text(json.dumps([provider]))
    with core("omp") as c:
        opts = read(c, "RK_AGENTOPTS", "omp")
        assert {x["id"] for x in opts} >= {"model", "thought_level"}
        assert not logfile.exists()
        preview = read(c, "RK_AGENTOPTS", "omp\tmock-large")
        assert next(x for x in preview if x["id"] == "model")["currentValue"] == "mock-large"
        switch(c, "omp", False)
        assert read(c, "RK_AGENTOPTS", "omp") == []
        assert read(c, "RK_QUOTA", "omp") == {}
        assert c.agents()["test-api"]["available"]
        switch(c, "test-api", False)
        switch(c, "omp", True)
        assert read(c, "RK_AGENTOPTS", "omp") == opts
        assert read(c, "RK_AGENTOPTS", "test-api") == []
        assert read(c, "RK_QUOTA", "test-api") == {}
        print("模型和思考档位、独立开关、关闭后选择和额度隐藏通过")
    with core("off") as c:
        assert not c.agents()["test-api"]["available"]
        assert read(c, "RK_AGENTOPTS", "omp") == opts
        switch(c, "test-api", True)
        assert json.loads(config.read_text()) == [provider]
        assert len(read(c, "RK_AGENTOPTS", "test-api")[0]["options"]) == 2
        print("重启后目录和开关保留，重新开启后配置完整")
        c.send(str(project),kind="CMD_ADD_PROJECT")
        _, fields = c.receive(kind="EV_PROJECT")
        c.send("omp", "fixture", None, json.dumps(dict(model="mock-large",thought_level="medium")),
               kind="CMD_NEW_THREAD", project=fields[1])
        wait(lambda: logfile.exists() and "prompt" in logfile.read_text())
        order = logfile.read_text().splitlines()
        for key in ("model","thinking"):
            assert order.index("set "+key) < order.index("answered "+key) < order.index("prompt"),order
        print("首问等待模型与原生思考选项确认通过")
