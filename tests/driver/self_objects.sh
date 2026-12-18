# cincel compiles part of its own source (src/util.c and src/lex.c) to the
# same .s and .o bytes in two different directories, with different time
# zones and locales (vault/CONTRACT.md, section 2.8, and the fixed point of
# scripts/bootstrap.sh).
set -u
fail() { echo "self_objects.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
here=$(cd "$(dirname "$0")" && pwd) || exit 1
src="$here/../../src"
[ -f "$src/util.c" ] || fail "cannot find src/ next to tests/"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT

# build DIR TZ LOCALE: copies the sources to DIR and compiles them there
# with the flags of the Makefile.
build() {
    mkdir -p "$1" || exit 1
    cp "$src"/*.h "$src/util.c" "$src/lex.c" "$1/" || exit 1
    for f in util lex; do
        (cd "$1" && TZ=$2 LANG=$3 LC_ALL=$3 "$CINCEL" -std=c11 -O2 -S "$f.c" -o "$f.s") \
            || fail "-S $f.c failed in $1"
        (cd "$1" && TZ=$2 LANG=$3 LC_ALL=$3 "$CINCEL" -std=c11 -O2 -c "$f.c" -o "$f.o") \
            || fail "-c $f.c failed in $1"
    done
}
build "$tmp/a" UTC C
build "$tmp/a-second-directory/with/a/longer/path" Asia/Tokyo C.UTF-8

for f in util.s util.o lex.s lex.o; do
    cmp "$tmp/a/$f" "$tmp/a-second-directory/with/a/longer/path/$f" \
        || fail "$f differs between the two directories"
done
grep -q "$tmp" "$tmp/a/util.s" "$tmp/a/lex.s" && fail "the assembly names the build directory"
exit 0
