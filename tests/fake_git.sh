#!/bin/sh
# git for the self tests (RCODE_TEST_BIN): killed on the first N `git status` calls, N in the file
# $RCODE_FAKE_GIT_FAILS (counted down), as a git that crashed or was killed would be; else the real one
# ($RCODE_REAL_GIT). A failure that passes: the resource is computed again (core/res.c, A5). With
# $RCODE_FAKE_GIT_SLOW, a push sleeps that many seconds first.
f=$RCODE_FAKE_GIT_FAILS
if [ -n "$f" ] && [ "$1" = status ] && [ -s "$f" ]; then
    n=$(cat "$f")
    if [ "$n" -gt 0 ]; then echo $((n - 1)) > "$f"; kill -9 $$; fi
fi
if [ "$1" = push ] && [ -n "$RCODE_FAKE_GIT_SLOW" ]; then sleep "$RCODE_FAKE_GIT_SLOW"; fi   # a push stuck on the network (C4, C5)
exec "$RCODE_REAL_GIT" "$@"
