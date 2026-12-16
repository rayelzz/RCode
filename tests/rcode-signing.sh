#!/bin/bash
# 用两次构建的真实产物核对 macOS 是否会认作同一应用。
set -euo pipefail
if [ "$#" -ne 2 ]; then echo "请传入更新前、更新后的两个 RCode.app 路径。" >&2; exit 2; fi
name=$(basename "$1" .app)
case "$name" in
    "RCode DEV") bundle=com.rayelzz.rcode.dev ;;
    "RCode") bundle=com.rayelzz.rcode ;;
    *) exit 2 ;;
esac
for app in "$@"; do
    codesign --verify --deep --strict "$app"
    test "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$app/Contents/Info.plist")" = "$bundle"
done
if cmp -s "$1/Contents/MacOS/$name" "$2/Contents/MacOS/$name"; then
    echo "需要两个内容不同的主程序才能验证升级。" >&2
    exit 2
fi
check_identity() {
    local requirement
    requirement=$(codesign -dr- "$1" 2>&1 | sed -n 's/^.*designated => //p')
    test -n "$requirement"
    codesign --verify --strict "-R=$requirement" "$2"
}
check_identity "$1" "$2"
check_identity "$2" "$1"
echo "两份不同构建均通过对方的签名要求。"
