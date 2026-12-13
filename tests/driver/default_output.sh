# Without -o the outputs are a.out, x.o and x.s in the current directory
# (vault/CONTRACT.md, section 2.4).
set -u
fail() { echo "default_output.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
here=$(cd "$(dirname "$0")" && pwd) || exit 1
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1
mkdir sub || exit 1
cp "$here/puts.s" sub/prog.s || exit 1

"$CINCEL" sub/prog.s || fail "linking exited with $?"
[ -f a.out ] || fail "a.out was not created"
[ "$(./a.out)" = "hello from cincel" ] || fail "a.out printed the wrong text"

"$CINCEL" -c sub/prog.s || fail "-c exited with $?"
[ -f prog.o ] || fail "-c did not create prog.o in the current directory"
[ -e sub/prog.o ] && fail "-c wrote next to the input"

# -S names its output x.s; checked with -### so no C compilation is needed.
printf 'int main(void) { return 0; }\n' > sub/unit.c
"$CINCEL" -### -S sub/unit.c 2> err || fail "-### -S exited with $?"
grep -q '"unit\.s"' err || fail "-S output is not unit.s: $(cat err)"
"$CINCEL" -### -c sub/unit.c 2> err || fail "-### -c exited with $?"
grep '^ *"as"' err | grep -q '"unit\.o"' || fail "-c output is not unit.o: $(cat err)"
exit 0
