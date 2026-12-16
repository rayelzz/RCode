#!/bin/bash
# 远程组件与桌面端共用构建身份。旧入口也只生成同一份完整包。
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"
if [[ "${1:-}" != --components ]]; then exec "$root/tools/package-macos.sh" "$@"; fi
channel="$2"
case "$channel" in dev|release) ;; *) exit 2 ;; esac
out="$root/build-$channel"
dest="$3"
if [[ "$(uname -s)-$(uname -m)" != Darwin-arm64 ]]; then
    echo "完整套件需要在 Apple Silicon Mac 上构建。" >&2
    exit 2
fi
python3 remote/protocol.py
cmake -S . -B "$out/host" -DRCODE_CHANNEL="$channel" -DRCODE_HOST_ONLY=ON -DCMAKE_BUILD_TYPE=Release
cmake --build "$out/host" -j8
for arch in arm64 amd64; do
    image="${RCODE_LINUX_IMAGE:-rcode-$channel-host}:$arch"
    if ! docker image inspect "$image" >/dev/null 2>&1; then
        docker build --platform "linux/$arch" -t "$image" - < remote/Linux.Dockerfile
    fi
    mkdir -p "$out/linux-$arch"
    docker run --rm --platform "linux/$arch" -v "$root:/src:ro" -v "$out/linux-$arch:/build" -w /build -e RCODE_CHANNEL="$channel" "$image" sh -ec '
        cmake -S /src -B /build -DRCODE_CHANNEL="$RCODE_CHANNEL" -DRCODE_HOST_ONLY=ON -DCMAKE_BUILD_TYPE=Release
        cmake --build /build -j6
        ./rcode-host --version'
done
version=$(tools/version.sh)
if [[ "$channel" == dev && -n "${RCODE_WINDOWS_TRUST_OUT:-}" ]]; then
    (cd remote && go run ./release -channel "$channel" -version "$version" -build "$out" -out "$dest" -windows-client-dir "$RCODE_WINDOWS_TRUST_OUT")
else
    (cd remote && go run ./release -channel "$channel" -version "$version" -build "$out" -out "$dest")
fi
codesign --verify --strict "$dest/rcode-host"
codesign --verify --strict "$dest/rcode-remote"
cp remote/README.md "$dest/使用说明.md"
