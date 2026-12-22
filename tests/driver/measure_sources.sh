# The programs of the measurement compile with the definitions of
# scripts/measure.py (vault/CONTRACT.md, section 8, which compiles them
# without -std): every unit of zlib (with test/minigzip.c) compiles with
# $CINCEL and those definitions, so gzlib.c sees lseek declared; and the
# sources of cincel compile as C23, the default of gcc 16, where
# thread_local is a keyword. Each part runs only where its input exists
# (zlib after make fetch, C23 with a gcc that knows -std=c23).
set -u
fail() { echo "measure_sources.sh: $*" >&2; exit 1; }
: "${TESTS_DIR:?TESTS_DIR must name the tests directory}"
: "${CINCEL:?CINCEL must name the compiler under test}"
root="$TESTS_DIR/.."
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT

defs=$(python3 - "$root/scripts" << 'PY'
import sys
sys.path.insert(0, sys.argv[1])
import measure
print(" ".join(measure.DEFINES["zlib"]))
PY
) || fail "cannot read DEFINES of scripts/measure.py"

zlib="$root/.cache/src/zlib-1.4"
if [ -f "$zlib/gzlib.c" ] && [ -f "$zlib/test/minigzip.c" ]; then
    cp "$zlib"/*.c "$zlib"/*.h "$zlib/test/minigzip.c" "$tmp/" || exit 1
    for unit in "$tmp"/*.c; do
        # shellcheck disable=SC2086
        "$CINCEL" -O2 $defs -c "$unit" -o "${unit%.c}.o" 2> "$tmp/err" ||
            fail "zlib $(basename "$unit") does not compile with '$defs': $(head -3 "$tmp/err")"
    done
fi

if command -v gcc > /dev/null 2>&1 && echo 'int x;' | gcc -std=c23 -fsyntax-only -x c - 2> /dev/null; then
    for f in "$root"/src/*.c; do
        gcc -std=c23 -fsyntax-only -I"$root/src" "$f" 2> "$tmp/err" ||
            fail "$(basename "$f") does not compile as C23: $(head -3 "$tmp/err")"
    done
fi
exit 0
