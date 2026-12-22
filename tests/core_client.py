"""直接和常驻后台（rcode --core）说话的客户端，给不经过窗口的测试用。消息编号从 src/proto/msg.h 读出来，格式同 src/proto/wire.c。

不读取用户的账号和资料：数据目录、家目录都由测试给出临时的。"""
from contextlib import contextmanager
from pathlib import Path
import json
import os
import re
import socket
import struct
import subprocess
import time

root = Path(__file__).resolve().parents[1]
exe = os.environ.get("RCODE_TEST_EXE") or str(root / "build-dev/debug/rcode")
header = re.sub(r"/\*.*?\*/", "", (root / "src/proto/msg.h").read_text(), flags=re.S)
ids = {}
for prefix, first in [("EV", 0), ("CMD", 100)]:
    body = header.split(prefix + "_NONE =", 1)[1].split("}", 1)[0]
    ids.update({key: i for i, key in enumerate(re.findall(prefix + r"_[A-Z_0-9]+", body), first + 1)})
resources = re.findall(r"RK_[A-Z_0-9]+", header.split("RK_NONE =", 1)[1].split("}", 1)[0])
layout = "<IqqiQQiii"
size = struct.calcsize(layout)
FRESH = 0x100      # RES_FRESH：重新读一次，不用后台留着的结果


def wait_until(check, seconds=8):
    end = time.monotonic() + seconds
    while not check():
        assert time.monotonic() < end, "等待超时"
        time.sleep(.03)


def pack(kind, strings, *, seq=0, ver=0, base=0, i1=0, i2=0, i3=0, project=0, thread=0):
    msg = struct.pack(layout, ids[kind], project, thread, seq, ver, base, i1, i2, i3)
    for s in list(strings) + [None] * (5 - len(strings)):
        if s is None:
            msg += struct.pack("<I", 0xffffffff)
        else:
            raw = s if isinstance(s, bytes) else s.encode()
            msg += struct.pack("<I", len(raw)) + raw
    return struct.pack("<I", len(msg)) + msg


def unpack(payload):
    fields, pos, values = struct.unpack_from(layout, payload), size, []
    for _ in range(5):
        n = struct.unpack_from("<I", payload, pos)[0]
        pos += 4
        values.append(None if n == 0xffffffff else payload[pos:pos+n].decode(errors="replace"))
        pos += 0 if n == 0xffffffff else n
    return values, fields


class Wire:
    """一条连接：发一条，收一条。"""

    def __init__(self, data, name, capabilities=0):
        self.sock = socket.socket(socket.AF_UNIX)
        self.sock.settimeout(8)
        self.sock.connect(str(Path(data) / "run/core.sock"))
        self.send((Path(data) / "run/core.token").read_text().strip(), name, kind="CMD_HELLO", i1=1, base=capabilities)

    def send(self, *strings, kind, **fields):
        self.sock.sendall(pack(kind, strings, **fields))

    def read(self, n):
        chunks = bytearray()
        while len(chunks) < n:
            part = self.sock.recv(n - len(chunks))
            assert part, "连接意外结束"
            chunks.extend(part)
        return bytes(chunks)

    def next(self):
        return self.read(struct.unpack("<I", self.read(4))[0])

    def close(self):
        self.send(kind="CMD_BYE")
        self.sock.close()


class Client(Wire):
    """一个窗口那样的客户端。"""

    def __init__(self, data, name="local", capabilities=0):
        super().__init__(data, name, capabilities)
        self.receive("EV_HELLO")

    def receive(self, kind):
        while True:
            values, fields = unpack(self.next())
            if fields[0] == ids[kind]:
                return values, fields

    def resource(self, name, path=None):
        """资源的 JSON"""
        code = resources.index(name) + 1
        self.send(path, kind="CMD_SUB", i1=code, i3=FRESH)
        while True:
            values, fields = self.receive("EV_RES")
            if fields[6] == code and (path is None or values[0] == path):
                assert fields[8] == 1, f"读取 {name} 失败"
                return json.loads(values[-1])

    def agents(self):
        return {a["id"]: a for a in self.resource("RK_AGENTS")}

    def setting(self, key, value):
        self.send(key, json.dumps(value), kind="CMD_SETTINGS_SET")
        self.receive("EV_SETTINGS")

    def quit(self):
        self.send(kind="CMD_QUIT")
        while self.sock.recv(1 << 16):      # 等它自己断开：这边先关，它写不出去就不再读后面的命令
            pass
        self.sock.close()


@contextmanager
def core(data, env, name="local", capabilities=0, **popen):
    """后台连同一个客户端，出来时退掉。"""
    data = Path(data)
    p = subprocess.Popen([exe, "--core"], env=dict(env, RCODE_DATA_DIR=str(data)), stdin=subprocess.DEVNULL, **popen)
    try:
        pid = data / "run/core.pid"
        wait_until(lambda: (data / "run/core.sock").exists() and pid.exists() and pid.read_text().strip() == str(p.pid))
        c = Client(data, name, capabilities)
        yield c
        c.quit()
        p.wait(timeout=10)
    finally:
        if p.poll() is None:
            p.terminate()
            p.wait(timeout=10)
