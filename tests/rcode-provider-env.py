"""在隔离 DEV 后台验证供应商命令查找，不执行真实 CLI 或读取用户配置。"""
from pathlib import Path
import runpy
import subprocess
import tempfile
import time

fixture = runpy.run_path(str(Path(__file__).with_name("rcode-c99.py")))
assert fixture["identity"]["CFBundleIdentifier"] == "com.rayelzz.rcode.dev"


def run(data, env, *, refresh=False):
    proc = subprocess.Popen([fixture["exe"], "--core"], env=dict(env, RCODE_DATA_DIR=str(data)),
                            stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        fixture["wait_until"](lambda: (data/"run/core.sock").exists() and (data/"run/core.pid").exists()
                              and (data/"run/core.pid").read_text().strip() == str(proc.pid))
        client = fixture["Client"](data, "test-provider-env")
        try:
            agents = client.agents()
            if refresh:
                # 超时发生在首次发布缓存之后，再向后台查询一次，确认没有被短 PATH 覆盖。
                time.sleep(.6)
                agents = client.agents()
            return {k for k in ("codex-cli", "claude-code") if agents[k]["installed"] and agents[k]["available"]}
        finally:
            client.send(kind="CMD_QUIT")
            client.sock.close()
            proc.wait(timeout=10)
    finally:
        if proc.poll() is None:
            proc.terminate()
            proc.wait(timeout=10)


with tempfile.TemporaryDirectory(prefix="rcode-env-", dir="/tmp") as tmp:
    home = Path(tmp)
    data, tools = home/"data", home/"tools"
    data.mkdir()
    tools.mkdir()
    for name in ("codex", "claude"):
        exe = tools/name
        exe.write_text("#!/bin/sh\nexit 1\n")
        exe.chmod(0o700)
    shell = home/"login"
    shell.write_text('#!/bin/sh\nexport PATH="$HOME/tools:/usr/bin:/bin"\nexec /bin/sh -c "$4"\n')
    shell.chmod(0o700)
    env = dict(HOME=tmp, SHELL=str(shell), PATH="/usr/bin:/bin", TERM="dumb", YCODE_NO_TRAY="1",
               YCODE_PROBE="off", YCODE_SELFTEST=tmp)
    both = {"codex-cli", "claude-code"}
    cache = data/"env.cache"
    # 上一版把打包工具的短 PATH 当作有效环境写到了磁盘。
    old = b"ycode-env 1\0" + bytes(shell) + b"\0" + str(int(time.time())).encode() + b"\0TERM=dumb\0PATH=/usr/bin:/bin\0"
    cache.write_bytes(old)
    cache.chmod(0o600)
    got = run(data, env)
    assert got == both, ("有旧缓存时首次返回的供应商", got)
    assert cache.read_bytes() != old and cache.stat().st_mode & 0o777 == 0o600
    print("旧缓存升级和首次供应商列表通过")
    cache.unlink()
    assert run(data, env) == both
    print("TERM=dumb 与精简 PATH 通过")
    good = cache.read_bytes()
    login = shell.read_text()
    shell.write_text("#!/bin/sh\nsleep 10\n")
    assert run(data, dict(env, YCODE_ENV_TIMEOUT="150"), refresh=True) == both
    assert cache.read_bytes() == good
    print("登录脚本超时不覆盖有效缓存")
    shell.write_text(login)
    cache.unlink()
    env["TERM"] = "xterm-256color"
    assert run(data, dict(env, __CFBundleIdentifier=fixture["identity"]["CFBundleIdentifier"])) == both
    print("图形启动器携带终端变量通过")
    cache.unlink()
    # 真正来自终端的自定义 PATH 继续生效，不能被登录配置替换。
    (home/"bin").mkdir()
    (home/"bin/codex").symlink_to(tools/"codex")
    assert run(data, dict(env, PATH=str(home/"bin")+":/usr/bin:/bin")) == {"codex-cli"}
    print("终端自定义 PATH 通过")

