#!/bin/bash
# 默认生成 DEV 完整包。--app 仅编译和签名工作台，--dmg 另生成桌面磁盘映像。
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
CHANNEL=dev
DMG=0
ZIP=1
KIT=1
for a in "$@"; do
    case "$a" in
        --dev) CHANNEL=dev ;;
        --release) CHANNEL=release ;;
        --c99) ;;  # 兼容旧入口，工具箱已是默认功能
        --app) ZIP=0; KIT=0 ;;
        --dmg) DMG=1 ;;
        --zip) ZIP=1; KIT=1 ;;
        --update-zip) ZIP=1; KIT=0 ;;
        *) echo "用法  $0 [--dev|--release] [--app|--zip|--update-zip] [--dmg]" >&2; exit 2 ;;
    esac
done
source "$ROOT/tools/macos-channel.sh"
cmake -S "$ROOT" -B "$B" -DRCODE_CHANNEL="$CHANNEL" -DRCODE_HOST_ONLY=OFF \
    -DCMAKE_BUILD_TYPE=Release -DYCODE_ASAN=OFF -DYCODE_MACOS_BUNDLE=ON
cmake --build "$B" -j8
BUILT="$B/$NAME.app"
verify_app "$BUILT"
STAGING=$(mktemp -d "$B/.package.XXXXXX")
trap 'rm -rf "$STAGING"' EXIT
APP="$STAGING/dist/$NAME.app"
mkdir "$STAGING/dist"
ditto "$BUILT" "$APP"
notarize() {   # <file to submit>
    xcrun notarytool submit "$1" --keychain-profile "$RCODE_NOTARY_PROFILE" --wait
}
if [ -n "${RCODE_SIGN_ID:-}" ]; then
    codesign --force --identifier "$ID.RCodeTranslation" --options runtime --timestamp --sign "$RCODE_SIGN_ID" "$APP/Contents/Helpers/RCodeTranslation"
    codesign --force --options runtime --timestamp --sign "$RCODE_SIGN_ID" "$APP"
    if [ -n "${RCODE_NOTARY_PROFILE:-}" ] && [ $DMG = 0 ]; then
        ditto -c -k --keepParent "$APP" "$STAGING/submit.zip"
        notarize "$STAGING/submit.zip"
        xcrun stapler staple "$APP"
    fi
fi
verify_app "$APP"
ARCH=$(lipo -archs "$APP/Contents/MacOS/$NAME" | tr ' ' '-')
BASE="$NAME"
if [[ "$CHANNEL" == release ]]; then BASE="rcode-$("$ROOT/tools/version.sh")-macos-$ARCH"; fi
if [[ "$CHANNEL" == dev && $KIT == 0 && $ZIP == 1 ]]; then BASE="rcode-dev-$("$ROOT/tools/version.sh")-macos-$ARCH"; fi
# 按签名后的实际文件字节数检查，模型和缓存不进入安装包。
check_size() {
    if [ "$ARCH" = arm64 ]; then
        python3 - "$1" <<'PY'
import sys
from pathlib import Path
item = Path(sys.argv[1])
size = (sum(p.stat().st_size for p in item.rglob("*") if p.is_file() and not p.is_symlink())
        if item.is_dir() else item.stat().st_size)
print(f"{item.name} 共 {size:,} 字节")
if size > 6_000_000:
    raise SystemExit(f"{item.name} 超出 6 MB 体积上限")
PY
    fi
}
check_size "$APP"
if [[ $KIT == 1 ]]; then
    "$ROOT/tools/build-remote.sh" --components "$CHANNEL" "$STAGING/dist/$COMPONENTS"
fi
if [[ $DMG == 1 ]]; then
OUT="$STAGING/$BASE.dmg"
STAGE="$STAGING/dmg"
mkdir -p "$STAGE"
ditto "$APP" "$STAGE/$NAME.app"   # ditto keeps the signature's extended attributes and symlinks
ln -s /Applications "$STAGE/Applications"
cp "$ROOT/packaging/icons/macos/AppIcon.icns" "$STAGE/.VolumeIcon.icns"
# the volume's own icon: a read-write image to set the folder flag on, then converted (SetFile ships with the
# command line tools; without it the image just has the generic disk icon)
RW="$STAGING/rw.dmg"
rm -f "$RW"
hdiutil create -quiet -volname "$NAME" -srcfolder "$STAGE" -fs HFS+ -format UDRW -ov "$RW"
if command -v SetFile >/dev/null 2>&1; then
    MNT=$(mktemp -d "$STAGING/mount.XXXXXX")
    hdiutil attach -quiet -nobrowse -noautoopen -mountpoint "$MNT" "$RW"
    SetFile -a C "$MNT" || true
    hdiutil detach -quiet "$MNT"
    rmdir "$MNT" 2>/dev/null || true
fi
hdiutil convert -quiet "$RW" -format UDZO -imagekey zlib-level=9 -o "$OUT"
rm -f "$RW"
rm -rf "$STAGE"
if [ -n "${RCODE_SIGN_ID:-}" ]; then
    codesign --force --timestamp --sign "$RCODE_SIGN_ID" "$OUT"
    if [ -n "${RCODE_NOTARY_PROFILE:-}" ]; then
        notarize "$OUT"
        xcrun stapler staple "$OUT"   # the ticket covers the app inside too
        xcrun stapler staple "$APP" || true   # (and the app's own copy, for the zip: the image's notarization made its ticket)
    fi
fi
check_size "$OUT"
hdiutil verify -quiet "$OUT"
fi
if [[ $ZIP == 1 ]]; then
    ditto -c -k --sequesterRsrc "$STAGING/dist" "$STAGING/$BASE.zip"
fi
# 校验完成才替换上次产物。快速编译不清掉上一次的完整包。
if [[ $KIT == 1 ]]; then
    if [[ -d "$B/dist" ]]; then mv "$B/dist" "$STAGING/previous"; fi
    mv "$STAGING/dist" "$B/dist"
    echo "$B/dist/$NAME.app"
else
    echo "$BUILT"
fi
for ext in zip dmg; do
    if [[ -f "$STAGING/$BASE.$ext" ]]; then
        mv -f "$STAGING/$BASE.$ext" "$B/"
        echo "$B/$BASE.$ext"
    fi
done
