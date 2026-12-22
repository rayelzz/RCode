#!/bin/bash
# 编译工具箱的系统翻译助手：build-translation.sh <源文件> <输出> [架构…]
set -eu
src=$1 out=$2
shift 2
if [ "$#" = 0 ]; then set -- "$(uname -m)"; fi
mkdir -p "$(dirname "$out")"
tmp=$(mktemp -d "$(dirname "$out")/.translation.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
for arch in "$@"; do
    xcrun swiftc -parse-as-library -target "$arch-apple-macosx13.0" -Osize -whole-module-optimization \
        -Xlinker -dead_strip -module-name RCodeTranslation "$src" -o "$tmp/$arch"
    xcrun strip -S -x "$tmp/$arch"
done
xcrun lipo -create "$tmp"/[a-z]* -output "$tmp/out"
codesign --force --sign - --identifier com.rayelzz.rcode.toolbox.RCodeTranslation "$tmp/out"
mv "$tmp/out" "$out"
