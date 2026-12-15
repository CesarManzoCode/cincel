# `-` as input (vault/CONTRACT.md, section 2.4): C from standard input with
# -x c (also -xc) to an executable, an object and assembly; -E reads it as
# C without -x; -x assembler reads assembly; without -x the other modes
# fail with status 1.
set -u
fail() { echo "stdin_input.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1

prog='#include <stdio.h>
int main(void) { puts("from stdin"); return 0; }'

printf '%s\n' "$prog" | "$CINCEL" -x c - -o p1 || fail "-x c - failed"
[ "$(./p1)" = "from stdin" ] || fail "p1 printed '$(./p1)'"
printf '%s\n' "$prog" | "$CINCEL" -xc - -o p2 || fail "-xc - failed"
[ "$(./p2)" = "from stdin" ] || fail "p2 printed '$(./p2)'"

printf '%s\n' "$prog" | "$CINCEL" -x c -c - -o s.o || fail "-x c -c - failed"
"$CINCEL" s.o -o p3 || fail "linking s.o failed"
[ "$(./p3)" = "from stdin" ] || fail "p3 printed '$(./p3)'"

printf '%s\n' "$prog" | "$CINCEL" -x c -S - -o s.s || fail "-x c -S - failed"
grep -q 'main' s.s || fail "-S output has no main"

printf '#define V 42\nint v = V;\n' | "$CINCEL" -E - > e.i || fail "-E - failed"
grep -q 'int v = 42;' e.i || fail "-E - output: $(cat e.i)"
grep -q '<stdin>' e.i || fail "-E - markers do not name <stdin>: $(cat e.i)"

# -x applies to the files after it; -x none goes back to extensions.
printf 'int helper(void) { return 3; }\n' > helper.txt
printf 'int helper(void);\nint main(void) { return helper() != 3; }\n' > main.c
"$CINCEL" -x c helper.txt -x none main.c -o p4 || fail "-x c file -x none failed"
./p4 || fail "p4 exited with $?"

printf '\t.globl main\nmain:\n\txorl %%eax, %%eax\n\tret\n\t.section .note.GNU-stack,"",@progbits\n' |
    "$CINCEL" -x assembler - -o p5 || fail "-x assembler - failed"
./p5 || fail "p5 exited with $?"

printf '%s\n' "$prog" | "$CINCEL" - -o p6 2> err
code=$?
[ "$code" -eq 1 ] || fail "stdin without -x exited with $code, expected 1"
[ -e p6 ] && fail "stdin without -x left an output"
exit 0
