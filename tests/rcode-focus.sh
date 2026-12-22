#!/bin/bash
# 在已解锁的桌面短暂激活测试应用，所有操作都核对测试进程编号。
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'touch "$work/quit"; wait; rm -rf "$work"' EXIT
app="$work/Target.app/Contents"
mkdir -p "$app/MacOS"
cat > "$app/Info.plist" <<'PLIST'
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>local.rcode-test.target</string>
<key>CFBundleExecutable</key><string>target</string>
<key>CFBundlePackageType</key><string>APPL</string>
</dict></plist>
PLIST
xcrun clang -fobjc-arc -Isrc tests/rcode-focus.m src/os/shortcut_mac.m src/os/tool_host_mac.m src/os/tool_selection_mac.m -framework Carbon -framework Cocoa -framework AVFoundation -framework NaturalLanguage -o "$work/probe"
cp "$work/probe" "$app/MacOS/target"
codesign --force --sign - "$work/Target.app"
"$app/MacOS/target" "$work" &
"$work/probe" "$work" "$!"
