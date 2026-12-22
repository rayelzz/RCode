"""隔离 DEV 后台，验证 ACP 首问、目录缓存、供应商开关和额度。"""
import json
from pathlib import Path
import sys
import tempfile

import core_client
from core_client import wait_until as wait


def read(client, resource, path):
    return client.resource(resource, path)


def core(probe):
    env = dict(HOME=str(root), PATH=str(root)+":/usr/bin:/bin", TERM="xterm",
               RCODE_SELFTEST=str(project), RCODE_NO_TRAY="1", RCODE_PROBE=probe)
    return core_client.core(data, env, "test-catalog", cwd=root)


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
        _, fields = c.receive("EV_PROJECT")
        c.send("omp", "fixture", None, json.dumps(dict(model="mock-large",thought_level="medium")),
               kind="CMD_NEW_THREAD", project=fields[1])
        wait(lambda: logfile.exists() and "prompt" in logfile.read_text())
        order = logfile.read_text().splitlines()
        for key in ("model","thinking"):
            assert order.index("set "+key) < order.index("answered "+key) < order.index("prompt"),order
        print("首问等待模型与原生思考选项确认通过")
