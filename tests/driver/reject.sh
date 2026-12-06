# -static and unknown options are rejected with status 1 and nothing is
# written (vault/CONTRACT.md, sections 2.3 and 2.5).
set -u
fail() { echo "reject.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
here=$(cd "$(dirname "$0")" && pwd) || exit 1
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1
cp "$here/puts.s" hello.s || exit 1

"$CINCEL" -static hello.s -o prog 2> err
code=$?
[ "$code" -eq 1 ] || fail "-static exited with $code, expected 1"
grep -q 'error' err || fail "-static gave no error message"
grep -q -- '-static' err || fail "the -static message does not name the option"
[ -e prog ] && fail "-static left an output file"

"$CINCEL" --no-such-option hello.s -o prog 2> err
code=$?
[ "$code" -eq 1 ] || fail "an unknown option exited with $code, expected 1"
grep -q 'no-such-option' err || fail "the message does not name the unknown option"
[ -e prog ] && fail "an unknown option left an output file"
exit 0
