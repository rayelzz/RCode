#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
xcrun clang -std=c99 -Isrc -Ithird_party/libuv/include tests/rcode-stream.c src/core/tool_stream.c src/base/{util,pb}.c \
    build-dev/third_party/libuv/libuv.a -lcurl -o "$work/stream"
node tests/rcode-stream.mjs "$work/stream"
