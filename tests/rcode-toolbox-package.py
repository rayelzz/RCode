"""把打好的工具箱安装包（tools/package-toolbox.sh）交给 RCode 装一遍：旧设置带过来，能启动，能读面板，重启还在，
卸载时数据按选择留下或删掉。用法：python3 tests/rcode-toolbox-package.py <包>。数据目录是临时的，监听、划词和剪贴板都关着。"""
from pathlib import Path
import json
import os
import subprocess
import sys
import tempfile
import time
import zipfile

from core_client import core, wait_until

ADD, CONFIRM, REMOVE = 1, 3, 6      # YC_PLUGIN_*
ID = "rcode/toolbox"
OFF = {"toolbox.enabled": False, "toolbox.selection": False, "toolbox.clipboard": False, "toolbox.ocrLanguage": "ja-JP"}


def install(client, package):
    client.send(str(package), kind="CMD_PLUGIN", i1=ADD)
    token, about = client.receive("EV_PLUGIN_STAGED")[0][:2]
    about = json.loads(about)
    assert about["id"] == ID and not about["replaces"], about
    client.send(token, kind="CMD_PLUGIN", i1=CONFIRM)
    while ID not in [p["id"] for p in json.loads(client.receive("EV_PLUGIN_COMMANDS")[0][0])]:
        pass
    return about["rights"].split("\n")[:-1]


def ready(client, panel):
    def read():
        o = client.resource("RK_PANEL", f"{ID}#{panel}")
        assert o["state"] != "failed", o
        return o if o["state"] == "ready" else None
    end = time.monotonic() + 10
    while not (o := read()):
        assert time.monotonic() < end, "工具箱没有启动"
        time.sleep(.1)
    return json.dumps(o["panel"], ensure_ascii=False)


def running(data):
    return subprocess.run(["pgrep", "-f", f"{data}/.*/bin/RCodeToolbox"], capture_output=True, text=True).stdout.split()


package = Path(sys.argv[1]).resolve()
with zipfile.ZipFile(package) as z:
    manifest = json.loads(z.read("rcode-plugin.json"))
with tempfile.TemporaryDirectory(prefix="rcode-box-", dir="/tmp") as tmp:
    data = Path(tmp).resolve() / "data"
    data.mkdir()
    env = dict(HOME=tmp, PATH="/usr/bin:/bin", TERM="xterm", SHELL="/bin/sh", USER=os.environ["USER"], LANG="en_US.UTF-8",
               YCODE_NO_TRAY="1", YCODE_PROBE="off", YCODE_SELFTEST=tmp)
    log = open(Path(tmp) / "log", "ab")
    with core(data, env, stdout=log, stderr=log) as client:      # 工具箱还在应用里的那一版留下的设置
        for key, value in OFF.items():
            client.setting(key, value)
    settings = data / "toolbox/settings.json"
    with core(data, env, stdout=log, stderr=log) as client:
        wait_until(settings.exists)
        assert json.loads(settings.read_text()) == OFF, settings.read_text()
        rights = install(client, package)
        assert rights == ["run\t./bin/RCodeToolbox", "background\t1", "uses\tai", "uses\tproviders", "uses\tselection"], rights
        for panel in (p["id"] for p in manifest["contributes"]["panels"]):
            assert len(ready(client, panel)) > 500
        assert '"value": "ja-JP", "do": "set"' in ready(client, "settings")
        assert len(running(data)) == 1
        (data / "toolbox/data").mkdir(exist_ok=True)
        (data / "toolbox/data/mine").write_text("kept")
    wait_until(lambda: not running(data))
    with core(data, env, stdout=log, stderr=log) as client:      # 重启后自己起来
        wait_until(lambda: len(running(data)) == 1)
        ready(client, "settings")
        client.send(ID, kind="CMD_PLUGIN", i1=REMOVE)
        wait_until(lambda: not running(data) and ID not in [p["id"] for p in client.resource("RK_PLUGINS")["plugins"]])
        assert (data / "toolbox/data/mine").read_text() == "kept" and settings.exists()
        install(client, package)
        ready(client, "settings")
        client.send(ID, kind="CMD_PLUGIN", i1=REMOVE, i2=1)
        wait_until(lambda: not running(data) and not (data / "toolbox").exists())
    log.close()
    said = (Path(tmp) / "log").read_text()
    assert "Sanitizer" not in said and "runtime error" not in said, said[-3000:]
print("安装包通过：旧设置带过来，启动、重启、卸载保留数据、卸载并删除数据")
