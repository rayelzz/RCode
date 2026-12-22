#!/bin/bash
# The quick local check (T4): what a push must pass, in about a minute, without the self tests (tests/run.sh):
# the unit tests, the layers (and R1, the core's toasts), the generated tables, the fuzz seeds replayed, the
# Windows and Linux sources compile-checked. Exit 1 on the first failing one. tools/hooks/pre-push runs it.
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${BUILD:-$ROOT/build-dev/debug}
cd "$ROOT"
step() { local name=$1; shift; local t0=$SECONDS out; if out=$("$@" 2>&1); then echo "ok    $name ($((SECONDS - t0)) s)"; else echo "FAIL  $name"; tail -20 <<<"$out"; exit 1; fi; }
if [ -f "$BUILD/CMakeCache.txt" ]; then
    step "configure" cmake -S . -B "$BUILD"
else
    step "configure" cmake -S . -B "$BUILD" -DCMAKE_BUILD_TYPE=Debug -DRCODE_ASAN=ON
fi
step "build" cmake --build "$BUILD" -j8 --target rcode rcode_unit
step "unit tests" sh -c "'$BUILD/rcode_unit' | tail -1 | grep -q ' 0 failed'"
step "layers" sh -c '[ -z "$(tools/check-deps.sh)" ]'
step "interface text tables" python3 -I tools/gen-i18n.py --check
step "agent marks table" python3 -I tools/gen-brand-icons.py --check
step "fuzz seeds" tools/fuzz.sh replay
step "Windows and Linux sources" tools/check-cross.sh
