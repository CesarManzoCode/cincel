#!/bin/sh
# zlib 1.4 (vault/CONTRACT.md, sections 5 and 6). Copies the pristine
# .cache/src/zlib-1.4 to build/zlib/ and runs there
# `CC=$CINCEL ./configure && make test` (zlib's own configure also builds
# and tests libz.so). Passes if both exit with 0 and the output has
# `*** zlib test OK ***`. The output goes to build/verify/zlib-test.log.
#
# For a compiler whose `-v` names neither gcc nor clang, zlib's configure
# falls into its generic branch and links libz.so with the literal command
# `cc -shared`, which is the system's gcc. LDSHARED, a variable that
# configure reads from the environment, makes cincel do that link too, with
# the soname and version script of zlib's own Linux branch (LIMITATIONS.md).
# Exit: 0 pass, 1 fail, 77 missing system tool.
set -u
HARNESS=zlib.sh
. "$(dirname -- "$0")/lib.sh"
need make ar as ld

SRC="$ROOT/.cache/src/zlib-1.4"
[ -f "$SRC/configure" ] || die "$SRC is missing (run make fetch)"

# A make above this one (make verify) must not override the CC that
# configure writes into zlib's Makefile.
unset MAKEFLAGS MFLAGS MAKELEVEL

work="$ROOT/build/zlib"
rm -rf "$work" && mkdir -p "$ROOT/build" || exit 1
cp -R "$SRC" "$work" || exit 1

log="$VERIFY/zlib-test.log"
ldshared="$CINCEL -shared -Wl,-soname,libz.so.1,--version-script,zlib.map"
(cd "$work" && CC=$CINCEL LDSHARED=$ldshared ./configure) > "$log" 2>&1
status=$?
if [ "$status" -ne 0 ]; then
    cat "$log"
    die "configure exited with $status"
fi
(cd "$work" && make test) >> "$log" 2>&1
status=$?
cat "$log"
[ "$status" -eq 0 ] || die "make test exited with $status"
grep -q '\*\*\* zlib test OK \*\*\*' "$log" || die "make test did not print '*** zlib test OK ***'"
echo "ZLIB ok"
exit 0
