#!/bin/bash
# 编译独立的 CUI 窗口。仅取样测试窗口，不操作已安装的应用或用户数据。
set -eu
cd "$(dirname "$0")/.."
if [[ "$(uname -s)" != Darwin || ! -f build-dev/third_party/cui/libcui.a ]]; then
    echo "需要 macOS 和已构建的 DEV。"; exit 77
fi
grep -q '^RCODE_CHANNEL:STRING=dev' build-dev/CMakeCache.txt
work=$(mktemp -d "$PWD/build-dev/.glass-test.XXXXXX")
trap 'rm -rf "$work"' EXIT
clang -O2 -std=gnu99 -fobjc-arc -DCUI_METAL -Ithird_party/cui/include \
    tests/rcode-glass.m build-dev/third_party/cui/libcui.a -o "$work/probe" \
    -framework Cocoa -framework Metal -framework IOSurface -framework QuartzCore -framework ScreenCaptureKit \
    -framework CoreMedia -framework CoreVideo -framework CoreText -framework OpenGL \
    -framework UserNotifications -framework Security -framework ApplicationServices
"$work/probe"
