#!/bin/bash
# 系统翻译单独编译。主程序保持 C99 和 Objective-C，不链接 Swift 运行库或原工具箱。
set -eu
app="$1"
name=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$app/Contents/Info.plist")
main="$app/Contents/MacOS/$name"
src="$(cd "$(dirname "$0")/.." && pwd)/src/os/ToolTranslation.swift"
helper="$app/Contents/Helpers/RCodeTranslation"
if [ "$2" = Release ]; then xcrun strip -S -x "$main"; fi
mkdir -p "$(dirname "$helper")"
if [ ! -x "$helper" ] || [ "$src" -nt "$helper" ] || [ "$0" -nt "$helper" ] || [ "$(lipo -archs "$helper")" != "$(lipo -archs "$main")" ]; then
    tmp=$(mktemp -d "$(dirname "$app")/.translation.XXXXXX")
    trap 'rm -rf "$tmp"' EXIT
    for arch in $(lipo -archs "$main"); do
        mkdir -p "$tmp/$arch"
        xcrun swiftc -parse-as-library -target "$arch-apple-macosx13.0" -Osize -whole-module-optimization \
            -Xlinker -dead_strip -module-name RCodeTranslation "$src" -o "$tmp/$arch/RCodeTranslation"
        xcrun strip -S -x "$tmp/$arch/RCodeTranslation"
    done
    set -- "$tmp"/*/RCodeTranslation
    if [ "$#" = 1 ]; then cp "$1" "$helper"; else xcrun lipo -create "$@" -output "$helper"; fi
fi
/bin/bash "$(dirname "$0")/sign-local-macos.sh" "$app" "$helper"
