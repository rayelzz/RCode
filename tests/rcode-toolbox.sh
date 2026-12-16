#!/bin/bash
# 真实 CUI 窗口（隐藏）、已打包的工具箱和本机模拟模型，不使用个人账号。
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
app="${1:-${RCODE_TEST_APP:-$root/build-dev/RCode DEV.app}}"
app=$(cd "$app" && pwd)
exe=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$app/Contents/Info.plist")
testdir="${RCODE_TEST_OUTPUT:-$(mktemp -d)}"
mkdir -p "$testdir"/{home/.ycode,data,shots,project/src}
cat >"$testdir/home/.ycode/agents.json" <<'JSON'
[
  {"id":"rcode-import-test","name":"测试接口","url":"http://127.0.0.1:9/v1","base":"codex-cli","key":"donor-secret","models":["fixture-text"],"env":{"TOKEN":"private"},"args":["unused"]},
  {"id":"mock","name":"不能覆盖","url":"https://duplicate.invalid","base":"codex-cli"},
  {"id":"rc-legacy","name":"旧存储服务","url":"https://legacy.invalid","base":"codex-cli","wire":"storage.legacy"},
  {"id":"rc-login","name":"订阅","base":"claude-code","home":"~/.other"},
  {"id":"rc-exec","name":"自定义命令","command":"unused","url":"https://cmd.invalid","base":"codex-cli"}
]
JSON
cp "$testdir/home/.ycode/agents.json" "$testdir/donor.json"
cp "$root/src/ui/main.c" "$testdir/project/src/main.c"
python3 - "$root" "$testdir/data/agents.json" <<'PY'
import sys, json, os
profiles = []
for agent, driver in [('mock', 'acp'),('mock-claude', 'claude'),('mock-codex', 'codex')]:
    profiles.append(dict(id=agent, name=agent, driver=driver, command=sys.executable,
                         args=['-I', f'{sys.argv[1]}/tests/mock_{driver}.py']))
if os.getenv('RCODE_TEST_ENDPOINT'):
    assert os.environ['RCODE_TEST_ENDPOINT'].startswith('http://127.0.0.1:')
    profiles[1].update(url=os.environ['RCODE_TEST_ENDPOINT'],key='fixture-key',
                       driver=os.environ.get('RCODE_TEST_DRIVER','claude'),
                       wire=os.environ.get('RCODE_TEST_WIRE','chat'), models=['fixture-text'])
with open(sys.argv[2], 'w') as f:
    json.dump(profiles, f)
PY
log="$testdir/rcode.log"
tray=(YCODE_NO_TRAY=1)
if [ "${RCODE_TEST_TRAY:-0}" = 1 ]; then
    tray=(YCODE_LINK=socket YCODE_CORE_LINGER=0 YCODE_TRAY_TEST="$testdir/menu" YCODE_TRAY_TEST_CONFIRM=no)
    trap 'touch "$testdir/menu.stop"' EXIT
fi
# Release 内没有合成截图入口。该模式验证实际发行包的界面、后台和文本交接。
if [ "${2:-}" != --release ]; then tray+=(RCODE_IMPORT_FIXTURE=1); fi
tray+=(RCODE_C99_FIXTURE="$root/tests/unit/data/images/t.png")
env -i HOME="$testdir/home" USER="$USER" SHELL=/bin/sh TMPDIR="$TMPDIR" LANG=en_US.UTF-8 PATH="$PATH" \
    RCODE_DATA_DIR="$testdir/data" "${tray[@]}" YCODE_SELFTEST="$testdir/project" \
    RCODE_TOOLBOX_TEST=c99 \
    YCODE_AGENT=mock YCODE_SELFTEST_TIMEOUT=46 YCODE_SELFTEST_FILE=src/main.c \
    YCODE_WINDOW="${YCODE_WINDOW:-1150x800}" YCODE_SHOT_DIR="$testdir/shots" \
    "$app/Contents/MacOS/$exe" >"$log" 2>&1 || { tail -16 "$log"; exit 1; }
grep -F 'selftest: toolbox returned=1 kept=1' "$log"
grep -F 'selftest: passed' "$log"
if [ "${RCODE_TEST_TRAY:-0}" = 1 ]; then
    python3 - "$testdir/menu" <<'PY'
import pathlib, re, sys
menu = pathlib.Path(sys.argv[1]).read_text()
group = re.search(r'^#0 (工具箱|Toolbox) >\n((?:  #\d+ .+\n)+)----$', menu, re.M)
assert group, menu
items = re.findall(r'#\d+ (.+)', group[2])
assert items in (['截图', '录屏', '语音输入', '翻译', '剪贴板', '笔记本'],
                 ['Screenshot', 'Screen recording', 'Dictation', 'Translate', 'Clipboard history', 'Notebook']), menu
PY
    if grep -Eq '单词本|Word [Bb]ook|自定义指令|工作流|窗口管理|生成图片|Workflow|Window management|Generate an image' "$testdir/menu"; then
        echo "菜单出现已移除的工具" >&2
        exit 1
    fi
fi
for name in tools translation clipboard search draft; do
    test -s "$testdir/shots/rcode-$name.png"
done
cmp "$testdir/donor.json" "$testdir/home/.ycode/agents.json"
if [ "${2:-}" = --release ]; then
    echo "发行包工作台与工具箱交接通过，结果位于 $testdir"
    exit 0
fi
python3 - "$testdir/data/agents.json" <<'PYIMPORT'
import json, pathlib, sys
p = pathlib.Path(sys.argv[1])
profiles = json.loads(p.read_text())
assert len(profiles) == 4 and profiles[0]['name'] == 'mock'
assert profiles[-1] == {'id': 'rcode-import-test', 'name': '测试接口', 'url': 'http://127.0.0.1:9/v1', 'base': 'codex-cli', 'models': ['fixture-text']}
assert p.stat().st_mode & 0o777 == 0o600
pictures = list((p.parent / "toolbox/data/captures").glob("*.png"))
assert len(pictures) == 1 and pictures[0].read_bytes().startswith(b"\x89PNG")
assert (p.parent / "received.png").read_bytes() == pictures[0].read_bytes()
assert "existing draft" in (p.parent / "mock-acp-prompt.txt").read_text()
PYIMPORT
! grep -Fq 'donor-secret' "$log"
test -s "$testdir/shots/rcode-import.png"
echo "工具箱回归通过，结果位于 $testdir"
