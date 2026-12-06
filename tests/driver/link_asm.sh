# A hand-written .s that calls puts is assembled and linked with as, ld and
# the glibc, directly and through an object file.
set -u
fail() { echo "link_asm.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
here=$(cd "$(dirname "$0")" && pwd) || exit 1
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1
cp "$here/puts.s" hello.s || exit 1

"$CINCEL" hello.s -o hello || fail "linking hello.s exited with $?"
out=$(./hello) || fail "./hello exited with $?"
[ "$out" = "hello from cincel" ] || fail "./hello printed '$out'"

"$CINCEL" -c hello.s -o hello.o || fail "assembling hello.s exited with $?"
"$CINCEL" hello.o -o hello2 || fail "linking hello.o exited with $?"
out=$(./hello2) || fail "./hello2 exited with $?"
[ "$out" = "hello from cincel" ] || fail "./hello2 printed '$out'"

# The temporaries of the link went to $TMPDIR and were removed.
mkdir t || exit 1
TMPDIR="$tmp/t" "$CINCEL" hello.s -o hello3 || fail "linking with TMPDIR exited with $?"
[ -z "$(ls -A t)" ] || fail "temporaries left in TMPDIR: $(ls -A t)"
exit 0
