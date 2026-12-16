# 由 macOS 构建、安装脚本加载。与 CMake 和远程组件共用版本定义。
case "$CHANNEL" in dev|release) ;; *) echo "版本无效" >&2; exit 2 ;; esac
IFS='|' read -r CHANNEL NAME ID FOLDER < <(grep "^$CHANNEL|" "$ROOT/packaging/channels.conf")
B="$ROOT/build-$CHANNEL"
PROFILE="$HOME/$FOLDER"
COMPONENTS="$NAME 组件"
for path in "${RCODE_DATA_DIR:-}" "${RCODE_LOCAL_DATA:-}"; do
    if [[ -n "$path" && "$path" != "$PROFILE" ]]; then
        echo "当前环境覆盖了数据目录，$NAME 应使用 $PROFILE" >&2
        exit 2
    fi
done
if [[ -L "$PROFILE" || -L "$B" || -L "$PROFILE/remote" || -L "$PROFILE/remote/bin" ||
      -n "${RCODE_REMOTE_ENV:-}" || -n "${RCODE_DESKTOP_EXE:-}" ]]; then
    echo "请核对 $NAME 的构建目录、数据目录和远程环境。" >&2
    exit 2
fi
if [[ "$CHANNEL" == dev ]]; then unset RCODE_SIGN_ID RCODE_RELEASE_KEY RCODE_NOTARY_PROFILE; fi
verify_app() {
    local plist="$1/Contents/Info.plist"
    [[ -x "$1/Contents/MacOS/$NAME" &&
       "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$plist")" == "$ID" &&
       "$(/usr/libexec/PlistBuddy -c 'Print :RCodeChannel' "$plist")" == "$CHANNEL" &&
       "$(/usr/libexec/PlistBuddy -c 'Print :RCodeDataFolder' "$plist")" == "$FOLDER" ]] || {
        echo "应用标识或数据目录不匹配，已停止操作。" >&2; return 1
    }
    codesign --verify --deep --strict "-R=identifier \"$ID\"" "$1"
}
