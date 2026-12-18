#!/bin/sh
# Makes `gcc` name cincel while scripts/sqlite.sh runs SQLite's test suite
# (vault/CONTRACT.md, section 5: SQLite's sources are compiled by cincel).
#
#   sqlite-gcc.sh DIR CINCEL
#
# test/shellB.test compiles ext/misc/fossildelta.c into a loadable extension
# with `exec gcc -shared -fPIC -I. -I.. ...` (on Linux it names gcc, not
# $CC), so without this the suite would build SQLite code with gcc. Writes
# DIR/gcc, which execs CINCEL (an absolute path) with the same arguments;
# sqlite.sh puts DIR first in PATH for the suite only, not for the build,
# whose host tools are compiled with `cc` as configure chooses.
# Exit: 0 written, 1 a usage error or a write failure.
set -u
HARNESS=sqlite-gcc.sh

die() {
    echo "$HARNESS: FAIL: $*" >&2
    exit 1
}

[ $# -eq 2 ] || die "usage: $HARNESS DIR CINCEL"
dir=$1
cincel=$2
case $cincel in
/*) ;;
*) die "CINCEL must be an absolute path: $cincel" ;;
esac
[ -x "$cincel" ] || die "$cincel is not an executable"
mkdir -p "$dir" || die "cannot create $dir"
quoted=$(printf '%s\n' "$cincel" | sed "s/'/'\\\\''/g") || exit 1
printf '#!/bin/sh\nexec '\''%s'\'' "$@"\n' "$quoted" > "$dir/gcc" || die "cannot write $dir/gcc"
chmod 755 "$dir/gcc" || die "cannot make $dir/gcc executable"
exit 0
