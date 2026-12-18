# The driver removes its temporaries and the partial output on every exit,
# successful or not, without atexit (die() runs exit_hook; atexit needs
# __dso_handle from crtbegin.o, which cincel does not link).
set -u
fail() { echo "exit_cleanup.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1
mkdir t || exit 1
TMPDIR="$tmp/t"
export TMPDIR

empty() { [ -z "$(ls -A t)" ] || fail "$1 left temporaries: $(ls -A t)"; }

printf 'int main(void) { return 0; }\n' > good.c
printf 'int main(void) { return undeclared; }\n' > bad.c

"$CINCEL" good.c -o good || fail "linking good.c exited with $?"
[ -x good ] || fail "good was not created"
empty "a successful link"

"$CINCEL" -c good.c -o good.o || fail "-c good.c exited with $?"
empty "a successful -c"

"$CINCEL" -c bad.c -o bad.o 2> err && fail "bad.c was accepted"
[ -e bad.o ] && fail "a failed -c left bad.o"
empty "a failed -c"

"$CINCEL" bad.c -o bad 2> err && fail "bad.c was linked"
[ -e bad ] && fail "a failed link left bad"
empty "a failed link"

"$CINCEL" -c missing.c -o missing.o 2> err && fail "a missing input was accepted"
empty "a missing input"
exit 0
