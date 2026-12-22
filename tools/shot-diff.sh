#!/bin/bash
# 对照工作台三个窗口尺寸下的静态画面。
#
#   tools/shot-diff.sh capture <dir> [path/to/rcode]   pictures into <dir>/<size>/*.png (a mock agent, a fresh data dir)
#   tools/shot-diff.sh compare <a> <b>                 every picture of <a> the same in <b>; a difference image per
#                                                      differing one in <b>/diff/ (when Python has PIL)
# The exit status is 0 when nothing differs (compare) or every picture was written (capture).
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
PY=${RCODE_TEST_PYTHON:-python3}
SIZES=${RCODE_SHOT_SIZES:-"1400x900 1100x600 900x700"}
WANT=11   # LAYOUTSHOTS' pictures

capture() {
    local out=$1 bin=${2:-$ROOT/build-dev/debug/rcode} work size log
    work=$(mktemp -d "${TMPDIR:-/tmp}/rcode-shots.XXXXXX")
    for size in $SIZES; do
        rm -rf "$work/proj" "$work/data" && mkdir -p "$work/proj/src" "$work/data" "$out/$size"
        (cd "$work/proj" && printf '# demo\n' > README.md && printf 'int main(void) { return 0; }\n' > src/main.c &&
            git init -q && git add . && git -c user.email=t@t -c user.name=t commit -qm init)
        printf '[{"id":"mock","name":"Mock agent","command":"%s","args":["-I","%s/tests/mock_acp.py"]}]' "$PY" "$ROOT" > "$work/data/agents.json"
        log=$(env RCODE_AGENT=mock RCODE_SELFTEST="$work/proj" RCODE_DATA_DIR="$work/data" RCODE_SHOT_DIR="$out/$size" \
              RCODE_WORKTREES_DIR="$work/worktrees" RCODE_TRASH_DIR="$work/trash" RCODE_NO_TRAY=1 RCODE_SELFTEST_TIMEOUT=180 \
              RCODE_WINDOW="$size" RCODE_SELFTEST_REUSE=1 RCODE_SELFTEST_FILE=README.md RCODE_SELFTEST_LAYOUTSHOTS=1 "$bin" 2>&1)
        if ! grep -q "selftest: layoutshots shots=$WANT" <<<"$log" || ! grep -q "selftest: passed" <<<"$log"; then
            echo "FAIL  capture at $size"; grep "selftest\|Sanitizer\|ERROR" <<<"$log" | tail -5; rm -rf "$work"; return 1
        fi
        echo "ok    $size: $(ls "$out/$size"/ls-*.png | wc -l | tr -d ' ') pictures"
    done
    rm -rf "$work"
}

compare() {
    local a=$1 b=$2 bad=0 n=0 f rel
    while IFS= read -r f; do
        rel=${f#"$a"/}
        n=$((n + 1))
        if [ ! -f "$b/$rel" ]; then echo "MISSING $rel"; bad=1; continue; fi
        if ! cmp -s "$f" "$b/$rel"; then
            echo "DIFFERS $rel"; bad=1
            mkdir -p "$b/diff"
            "$PY" -I - "$f" "$b/$rel" "$b/diff/$(tr / _ <<<"$rel")" <<'EOF' 2>/dev/null || true
import sys
from PIL import Image, ImageChops
a, b = Image.open(sys.argv[1]).convert("RGB"), Image.open(sys.argv[2]).convert("RGB")
if a.size != b.size:
    print("        sizes", a.size, b.size); sys.exit()
d = ImageChops.difference(a, b)
box = d.getbbox()
print("        differs in", box)
d.point(lambda v: 255 if v else 0).save(sys.argv[3])
EOF
        fi
    done < <(find "$a" -name 'ls-*.png' -not -path '*/diff/*' | sort)
    [ "$n" -gt 0 ] || { echo "no pictures in $a"; return 1; }
    [ $bad = 0 ] && echo "ok    $n pictures the same"
    return $bad
}

case "${1:-}" in
capture) [ $# -ge 2 ] || { echo "usage: $0 capture <dir> [rcode]"; exit 2; }; capture "$2" "${3:-}" ;;
compare) [ $# -eq 3 ] || { echo "usage: $0 compare <a> <b>"; exit 2; }; compare "$2" "$3" ;;
*) sed -n '2,9p' "$0"; exit 2 ;;
esac
