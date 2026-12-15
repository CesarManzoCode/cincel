#!/bin/sh
# Lua 5.4.9 (vault/CONTRACT.md, sections 5 and 6). Copies the pristine
# .cache/src/lua-5.4.9 to build/lua/ and its test suite to build/lua/testes/,
# builds with `make linux CC=$CINCEL` (no other option, no file touched) and
# runs `../src/lua -e"_U=true" all.lua` in build/lua/testes/. Passes if the
# suite exits with 0 and prints `final OK !!!`. The build output goes to
# build/verify/lua-build.log and the suite's to build/verify/lua-tests.log.
# Exit: 0 pass, 1 fail, 77 missing system tool.
set -u
HARNESS=lua.sh
. "$(dirname -- "$0")/lib.sh"
need make ar ranlib as ld

SRC="$ROOT/.cache/src/lua-5.4.9"
TESTS="$ROOT/.cache/src/lua-5.4.9-tests"
[ -f "$SRC/src/lua.c" ] || die "$SRC is missing (run make fetch)"
[ -f "$TESTS/all.lua" ] || die "$TESTS is missing (run make fetch)"

# A make above this one (make verify) must not pass its own variables, CC
# among them, down to Lua's makefiles.
unset MAKEFLAGS MFLAGS MAKELEVEL

work="$ROOT/build/lua"
rm -rf "$work" && mkdir -p "$ROOT/build" || exit 1
cp -R "$SRC" "$work" || exit 1
cp -R "$TESTS" "$work/testes" || exit 1

build_log="$VERIFY/lua-build.log"
(cd "$work" && make linux "CC=$CINCEL") > "$build_log" 2>&1
status=$?
cat "$build_log"
[ "$status" -eq 0 ] || die "make linux CC=$CINCEL exited with $status"
[ -x "$work/src/lua" ] || die "make linux built no src/lua"

test_log="$VERIFY/lua-tests.log"
(cd "$work/testes" && ../src/lua -e"_U=true" all.lua) > "$test_log" 2>&1
status=$?
tail -n 40 "$test_log"
[ "$status" -eq 0 ] || die "all.lua exited with $status"
grep -q 'final OK !!!' "$test_log" || die "all.lua did not print 'final OK !!!'"
echo "LUA ok"
exit 0
