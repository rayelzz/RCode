#!/bin/bash
# 本机产物共用一个签名入口。先签嵌入的可执行文件，再签整个应用。
set -eu
dir=$(cd "$(dirname "$0")" && pwd)
app=$1
shift
bundle=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$app/Contents/Info.plist")
identity=-
if [ -z "${RCODE_SIGN_ID:-}" ]; then
    identity=$("$dir/make-dev-cert.sh" --identity)
fi
opts=(--force --sign "$identity")
if [ "$identity" != - ]; then
    opts+=(--keychain "${RCODE_DEV_KEYCHAIN:-$HOME/Library/Keychains/rcode-dev.keychain-db}")
fi
for component in "$@"; do codesign "${opts[@]}" --identifier "$bundle.$(basename "$component")" "$component"; done
codesign "${opts[@]}" "$app"
codesign --verify --deep --strict "$app"
if [ "$identity" != - ]; then
    codesign --verify --strict "-R=identifier \"$bundle\" and certificate leaf = H\"$identity\"" "$app"
    echo "已使用 RCode 本机固定签名"
elif [ -z "${RCODE_SIGN_ID:-}" ]; then
    echo "尚未配置本机签名，临时签名在更新后可能需要重新授权。可执行 tools/make-dev-cert.sh。"
fi
