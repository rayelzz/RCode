#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
xcrun clang -fobjc-arc -Isrc tests/rcode-keys.m src/os/tool_host_mac.m src/os/tool_selection_mac.m -framework Carbon -framework Cocoa -framework AVFoundation -framework Vision -framework NaturalLanguage -o "$work/keys"
"$work/keys"
xcrun clang -fobjc-arc -Isrc tests/rcode-clipboard.m src/os/shortcut_mac.m src/os/tool_host_mac.m src/os/tool_selection_mac.m -framework Carbon -framework Cocoa -framework AVFoundation -framework NaturalLanguage -o "$work/clipboard"
"$work/clipboard"
xcrun clang -fobjc-arc -Isrc tests/rcode-selection.m -framework Cocoa -o "$work/selection"
"$work/selection"
xcrun clang -fobjc-arc -Isrc tests/rcode-permissions.m src/os/tool_host_mac.m -framework Cocoa -framework AVFoundation -framework Speech -o "$work/permissions"
"$work/permissions" "$PWD/build-dev/RCode DEV.app"
xcrun clang -fobjc-arc -Isrc -Ithird_party/libuv/include tests/rcode-ocr.m src/toolbox/annotations.c src/base/util.c build-dev/third_party/libuv/libuv.a src/os/tool_ocr_mac.m src/os/tool_markup_mac.m -framework CoreImage -framework CoreText -framework Cocoa -framework ImageIO -framework Vision -o "$work/ocr"
"$work/ocr" "$work/sample.png"
