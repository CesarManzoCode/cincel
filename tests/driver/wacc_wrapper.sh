# The cincel-wacc wrapper (vault/CONTRACT.md, section 6 and D16): the
# executable has no extension and lands next to the source even from another
# directory; -c gives X.o and -S gives X.s next to it; -lm reaches the link;
# the optimization flags are accepted; the stage flags (--lex ... --codegen)
# leave no output and still reject an invalid program.
set -u
fail() { echo "wacc_wrapper.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
: "${TESTS_DIR:?TESTS_DIR must name the tests directory}"
wrapper="$TESTS_DIR/../scripts/wacc/cincel-wacc"
[ -x "$wrapper" ] || fail "$wrapper is not executable"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/src" "$tmp/elsewhere" || exit 1
cd "$tmp/elsewhere" || exit 1

cat > "$tmp/src/prog.c" <<'SRC'
#include <math.h>
int main(void)
{
    volatile double x = 2.0;
    return (int)sqrt(x * 8.0) + 1;
}
SRC
cat > "$tmp/src/bad.c" <<'SRC'
int main(void) { return 0 }
SRC
only() {
    # only NAME...: the source directory holds exactly the .c files and NAME...
    want=$(printf '%s\n' bad.c prog.c "$@" | sort | tr '\n' ' ')
    have=$(ls "$tmp/src" | sort | tr '\n' ' ')
    [ "$want" = "$have" ] || fail "expected '$want' in the source directory, found '$have'"
    [ -z "$(ls -A "$tmp/elsewhere")" ] || fail "output left in the current directory: $(ls -A)"
}

"$wrapper" "$tmp/src/prog.c" -lm || fail "linking exited with $?"
only prog
[ -x "$tmp/src/prog" ] || fail "prog is not executable"
"$tmp/src/prog"
[ $? -eq 5 ] || fail "prog returned the wrong status"
rm -f "$tmp/src/prog"

"$wrapper" -c "$tmp/src/prog.c" || fail "-c exited with $?"
only prog.o
rm -f "$tmp/src/prog.o"

"$wrapper" -S "$tmp/src/prog.c" || fail "-S exited with $?"
only prog.s
grep -q 'main' "$tmp/src/prog.s" || fail "prog.s does not define main"
rm -f "$tmp/src/prog.s"

for opt in --fold-constants --eliminate-unreachable-code --propagate-copies --eliminate-dead-stores; do
    "$wrapper" $opt -S "$tmp/src/prog.c" || fail "$opt -S exited with $?"
    only prog.s
    rm -f "$tmp/src/prog.s"
done
"$wrapper" --eliminate-dead-stores "$tmp/src/prog.c" -lm || fail "optimized link exited with $?"
only prog
rm -f "$tmp/src/prog"

for stage in --lex --parse --validate --tacky --codegen; do
    TMPDIR="$tmp/elsewhere" "$wrapper" $stage "$tmp/src/prog.c" || fail "$stage exited with $?"
    only
    TMPDIR="$tmp/elsewhere" "$wrapper" $stage "$tmp/src/bad.c" 2> /dev/null \
        && fail "$stage accepted an invalid program"
    only
done

"$wrapper" "$tmp/src/bad.c" 2> /dev/null && fail "an invalid program was accepted"
only
exit 0
