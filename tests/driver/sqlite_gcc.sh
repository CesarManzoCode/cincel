# scripts/sqlite-gcc.sh writes a `gcc` that execs cincel with the same
# arguments, so the `exec gcc -shared -fPIC ...` of SQLite's
# test/shellB.test compiles fossildelta.c with cincel, not with gcc.
set -u
fail() { echo "sqlite_gcc.sh: $*" >&2; exit 1; }
tests=${TESTS_DIR:-$(cd "$(dirname "$0")/.." && pwd)}
root=$(cd "$tests/.." && pwd) || exit 1
tool="$root/scripts/sqlite-gcc.sh"
[ -f "$tool" ] || fail "cannot find scripts/sqlite-gcc.sh"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT

# A stand-in for cincel, in a directory whose name needs quoting, that
# records its arguments one per line.
mkdir -p "$tmp/it's here" || exit 1
fake="$tmp/it's here/cincel"
printf '#!/bin/sh\nfor a in "$@"; do printf "%%s\\n" "$a"; done > "%s"\n' "$tmp/args" > "$fake"
chmod 755 "$fake" || exit 1

sh "$tool" "$tmp/bin" "$fake" || fail "writing the alias failed"
[ -x "$tmp/bin/gcc" ] || fail "no executable $tmp/bin/gcc"

# First in PATH, `gcc` is the alias, and it passes the arguments unchanged.
(PATH="$tmp/bin:$PATH" && cd "$tmp" && gcc -shared -fPIC -I. -I.. -o 'a b.so' x.c) ||
    fail "running gcc through PATH failed"
printf '%s\n' -shared -fPIC -I. -I.. -o 'a b.so' x.c > "$tmp/want"
cmp -s "$tmp/want" "$tmp/args" || fail "the arguments differ: $(cat "$tmp/args")"

# A relative or missing CINCEL is refused.
sh "$tool" "$tmp/bin2" build/cincel 2> /dev/null && fail "a relative CINCEL was accepted"
sh "$tool" "$tmp/bin3" "$tmp/none" 2> /dev/null && fail "a missing CINCEL was accepted"
sh "$tool" "$tmp/bin4" 2> /dev/null && fail "a missing argument was accepted"
exit 0
