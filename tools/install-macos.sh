#!/bin/bash
# 只更新所选版本的工作台和配套组件。用户数据库、设备身份及偏好由该版独立管理。
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
case "$*" in
    ""|--dev) CHANNEL=dev ;;
    --release) CHANNEL=release ;;
    *) echo "用法  $0 [--dev|--release]" >&2; exit 2 ;;
esac
source "$ROOT/tools/macos-channel.sh"
app="/Applications/$NAME.app"
bin="$PROFILE/remote/bin"
kit="$B/dist/$COMPONENTS"
verify_app "$B/dist/$NAME.app"
if [[ -L "$app" ]]; then echo "应用安装位置是链接，已停止安装。" >&2; exit 2; fi
if [[ -e "$app" ]]; then verify_app "$app"; fi
for exe in "$app/Contents/MacOS/$NAME" "$bin/rcode-host" "$bin/rcode-remote"; do
    if [[ -e "$exe" ]] && lsof -t "$exe" >/dev/null 2>&1; then
        echo "请先退出正在使用的 $NAME 及其后台服务。" >&2
        exit 1
    fi
done
verify_kit() {
    local dir=$1 exe
    for exe in rcode-host rcode-remote; do
        codesign --verify --strict "-R=identifier \"$ID.$exe\"" "$dir/$exe"
    done
    python3 - "$dir" "$CHANNEL" "$("$ROOT/tools/version.sh")" <<'PY'
from pathlib import Path
import hashlib,json,sys
folder=Path(sys.argv[1])
m=json.loads((folder/'manifest.json').read_text())
if m['channel']!=sys.argv[2] or m['version']!=sys.argv[3] or not (folder/'manifest.sig').is_file():
    raise SystemExit('远程组件和工作台的版本不一致')
for name in ('darwin-arm64','linux-amd64','linux-arm64'):
    if hashlib.sha256((folder/(name+'.tar.gz')).read_bytes()).hexdigest()!=m['files'][name]['sha256']:
        raise SystemExit('远程组件校验失败')
PY
}
verify_kit "$kit"
umask 077
mkdir -p "$PROFILE/remote"
stage=$(mktemp -d "/Applications/.rcode-$CHANNEL.XXXXXX")
parts=$(mktemp -d "$PROFILE/remote/.install.XXXXXX")
restore() {
    if [[ -d "$stage/old.app" && ! -e "$app" ]]; then mv "$stage/old.app" "$app"; fi
    if [[ -d "$parts/old" && ! -e "$bin" ]]; then mv "$parts/old" "$bin"; fi
}
trap 'restore; rm -rf "$stage" "$parts"' EXIT
ditto "$B/dist/$NAME.app" "$stage/$NAME.app"
ditto "$kit" "$parts/new"
verify_app "$stage/$NAME.app"
verify_kit "$parts/new"
if [[ -d "$app" ]]; then mv "$app" "$stage/old.app"; fi
if [[ -d "$bin" ]]; then mv "$bin" "$parts/old"; fi
mv "$parts/new" "$bin"
if ! mv "$stage/$NAME.app" "$app"; then mv "$bin" "$parts/new"; exit 1; fi
printf '已安装 %s\n配套组件 %s\n数据目录 %s\n' "$app" "$bin" "$PROFILE"
