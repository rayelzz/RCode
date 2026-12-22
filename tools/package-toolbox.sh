#!/bin/bash
# 打包 macOS 工具箱插件，得到 build-dev/toolbox/rcode-toolbox-<版本>-macos-<架构>.zip。
# DEV 和正式版用同一份包，数据目录由启动它的 RCode 给。版本号写在 packaging/plugins/toolbox/rcode-plugin.json。
# 上架：把包传到 RCode 仓库的 toolbox-v<版本> 发行页，再改 rcode-plugins 的 plugins/rcode/toolbox.json（docs/plugins.md）。
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
B="$ROOT/build-dev/toolbox"
LIMIT=6000000
cmake -S "$ROOT" -B "$B" -DRCODE_CHANNEL=dev -DRCODE_HOST_ONLY=OFF -DCMAKE_BUILD_TYPE=Release -DYCODE_ASAN=OFF -DYCODE_MACOS_BUNDLE=OFF -DRCODE_TOOLBOX=ON
cmake --build "$B" -j8 --target RCodeToolbox RCodeTranslation
STAGING=$(mktemp -d "$B/.package.XXXXXX")
trap 'rm -rf "$STAGING"' EXIT
P="$STAGING/toolbox"
mkdir -p "$P/bin"
for f in rcode-plugin.json LICENSE NOTICE THIRD-PARTY-LICENSES.txt RayType-AGPL-3.0.txt bin/RCodeToolbox bin/RCodeTranslation; do cp "$B/toolbox/$f" "$P/$f"; done
xcrun strip -S -x "$P/bin/RCodeToolbox"
sign=(--force --sign "${RCODE_SIGN_ID:--}")
if [ -n "${RCODE_SIGN_ID:-}" ]; then sign+=(--options runtime --timestamp); fi
codesign "${sign[@]}" --identifier com.rayelzz.rcode.toolbox "$P/bin/RCodeToolbox"
codesign "${sign[@]}" --identifier com.rayelzz.rcode.toolbox.RCodeTranslation "$P/bin/RCodeTranslation"
codesign --verify --strict "$P/bin/RCodeToolbox" "$P/bin/RCodeTranslation"
if otool -L "$P/bin/RCodeToolbox" | grep -q libswift; then echo "工具箱主程序不应链接 Swift 运行库" >&2; exit 1; fi
python3 "$ROOT/tests/toolbox.py" "$P/bin/RCodeToolbox" pages store   # 打出来的这一份能启动、能说话、能存数据
VERSION=$(/usr/bin/plutil -extract version raw "$P/rcode-plugin.json")
ZIP="rcode-toolbox-$VERSION-macos-$(lipo -archs "$P/bin/RCodeToolbox" | tr ' ' '-').zip"
find "$P" -exec touch -t 202601010000 {} +
(cd "$P" && find . -type f | sed 's#^\./##' | LC_ALL=C sort | TZ=UTC zip -q -X -9 "$STAGING/$ZIP" -@)
SIZE=$(stat -f %z "$STAGING/$ZIP")
if [ "$SIZE" -gt $LIMIT ]; then echo "$ZIP 共 $SIZE 字节，超出 6 MB" >&2; exit 1; fi
if [ -x "$ROOT/build-dev/debug/ycode" ]; then python3 "$ROOT/tests/rcode-toolbox-package.py" "$STAGING/$ZIP"   # 由 RCode 装一遍
else echo "没有 build-dev/debug/ycode，跳过由 RCode 安装的检查"; fi
mv -f "$STAGING/$ZIP" "$B/$ZIP"
echo "$B/$ZIP"
echo "大小 $SIZE  SHA-256 $(shasum -a 256 "$B/$ZIP" | cut -d' ' -f1)"
