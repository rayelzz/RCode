#!/bin/sh
# 只为本机开发版创建独立签名，不修改系统信任。重复执行必须复用已有证书。
# --identity 只读取当前签名标识，不生成密钥。--remove 仅供手动清理。
# RCODE_DEV_KEYCHAIN 可为测试指定其他钥匙串。
set -eu
NAME="rcode dev"
KC=${RCODE_DEV_KEYCHAIN:-$HOME/Library/Keychains/rcode-dev.keychain-db}
SERVICE=com.rayelzz.rcode.dev-signing
umask 077

on_list() { security list-keychains -d user | tr -d '"' | sed 's/^ *//' | grep -Fxq "$KC"; }

if [ "${1:-}" = --remove ]; then
    if on_list; then
        rest=$(security list-keychains -d user | tr -d '"' | sed 's/^ *//' | grep -Fxv "$KC" || true)
        # shellcheck disable=SC2086
        security list-keychains -d user -s $rest
    fi
    [ -e "$KC" ] && security delete-keychain "$KC"
    security delete-generic-password -a "$KC" -s "$SERVICE" >/dev/null 2>&1 || true
    echo "已移除 $KC"
    exit 0
fi

identity() { security find-identity -p codesigning "$KC" 2>/dev/null | awk -v n="\"$NAME\"" 'index($0, n) { print $2; exit }'; }

# 新建的钥匙串使用本机随机密码，只存入个人钥匙串。旧版仍按原约定解锁。
if [ -e "$KC" ]; then
    PASS=$(security find-generic-password -a "$KC" -s "$SERVICE" -w 2>/dev/null) || PASS=rcode-dev
    security unlock-keychain -p "$PASS" "$KC"
    ID=$(identity)
    if [ -z "$ID" ]; then
        echo "RCode 的签名钥匙串内没有可用身份，请恢复原证书。" >&2
        exit 1
    fi
    if [ "${1:-}" = --identity ]; then printf '%s\n' "$ID"; else echo "已复用 RCode 本机签名"; fi
    exit 0
fi
if security find-generic-password -a "$KC" -s "$SERVICE" >/dev/null 2>&1; then
    echo "RCode 曾在本机启用固定签名，当前找不到原钥匙串，请恢复 $KC。" >&2
    exit 1
fi
if [ "${1:-}" = --identity ]; then
    if [ -n "${RCODE_DEV_KEYCHAIN:-}" ]; then echo "未找到指定的 RCode 签名钥匙串。" >&2; exit 1; fi
    echo -
    exit 0
fi
PASS=$(openssl rand -hex 32)
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
cat > "$TMP/cert.cnf" <<EOF
[req]
distinguished_name = dn
x509_extensions = ext
prompt = no
[dn]
CN = $NAME
[ext]
basicConstraints = critical,CA:false
keyUsage = critical,digitalSignature
extendedKeyUsage = critical,codeSigning
EOF
openssl req -x509 -newkey rsa:2048 -nodes -keyout "$TMP/key.pem" -out "$TMP/cert.pem" -days 3650 -config "$TMP/cert.cnf" 2>/dev/null
# the keychain reads PKCS#12 only with the old ciphers: OpenSSL 3 needs -legacy, LibreSSL (macOS's own) has them already
openssl pkcs12 -export -legacy -inkey "$TMP/key.pem" -in "$TMP/cert.pem" -out "$TMP/id.p12" -passout pass:x -name "$NAME" 2>/dev/null ||
    openssl pkcs12 -export -inkey "$TMP/key.pem" -in "$TMP/cert.pem" -out "$TMP/id.p12" -passout pass:x -name "$NAME"

security create-keychain -p "$PASS" "$KC"
security add-generic-password -a "$KC" -s "$SERVICE" -l "RCode 本机签名" -w "$PASS" >/dev/null
security set-keychain-settings "$KC"   # never locks by itself
security unlock-keychain -p "$PASS" "$KC"
security import "$TMP/id.p12" -k "$KC" -P x -T /usr/bin/codesign >/dev/null
security set-key-partition-list -S apple-tool:,apple:,codesign: -s -k "$PASS" "$KC" >/dev/null   # codesign uses the key without asking
on_list || security list-keychains -d user -s "$KC" $(security list-keychains -d user | tr -d '"')
test -n "$(identity)"
echo "已创建 RCode 本机签名"
