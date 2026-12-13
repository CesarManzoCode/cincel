# C compiled end to end (vault/CONTRACT.md, sections 2.4, 2.7 and 2.8):
# -S writes AT&T text with .file, .ident and the GNU-stack note; -c makes an
# object whose .comment names cincel; a full link runs; the output does not
# depend on the directory or on repeated runs; temporaries are removed; and
# a program with an error leaves no output.
set -u
fail() { echo "codegen.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1
mkdir a b t || exit 1

cat > a/hola.c <<'SRC'
#include <stdio.h>
static int twice(int x) { return 2 * x; }
int shared = 3;
int main(void)
{
    switch (shared) {
    case 0: puts("0"); break;
    case 1: puts("1"); break;
    case 2: puts("2"); break;
    case 3: printf("hola %d\n", twice(shared)); break;
    case 4: puts("4"); break;
    }
    return 0;
}
SRC
cp a/hola.c b/hola.c || exit 1

(cd a && "$CINCEL" -S hola.c) || fail "-S exited with $?"
s=a/hola.s
[ -f "$s" ] || fail "-S did not write hola.s"
grep -q '^[[:space:]]*\.file[[:space:]]*"hola\.c"' "$s" || fail "no .file with the name as given"
grep -q '^[[:space:]]*\.ident[[:space:]]*"cincel 0\.1\.0"' "$s" || fail "no .ident"
grep -q '\.note\.GNU-stack,"",@progbits' "$s" || fail "no GNU-stack note"
grep -q '^[[:space:]]*\.globl[[:space:]]*main' "$s" || fail "main is not global"
grep -q '^[[:space:]]*\.type[[:space:]]*main, @function' "$s" || fail "main has no type"
grep -q '^[[:space:]]*\.size[[:space:]]*main, \.-main' "$s" || fail "main has no size"
grep -q 'call[[:space:]]*printf@PLT' "$s" || fail "external call not through the PLT"
grep -q 'shared@GOTPCREL(%rip)' "$s" || fail "global object not reached through the GOT"
grep -q 'call[[:space:]]*twice$' "$s" || fail "local call goes through the PLT"
grep -q '%rbp' "$s" || fail "no %rbp frame"
grep -q '\.LJT' "$s" || fail "no jump table for a dense switch"
grep -q '\.comm' "$s" && fail ".comm used instead of explicit definitions"

(cd a && "$CINCEL" -S hola.c -o again.s) || fail "second -S exited with $?"
cmp -s a/hola.s a/again.s || fail "two runs differ"
(cd b && "$CINCEL" -S hola.c) || fail "-S in another directory exited with $?"
cmp -s a/hola.s b/hola.s || fail "output depends on the directory"

(cd a && "$CINCEL" -c hola.c) || fail "-c exited with $?"
[ -f a/hola.o ] || fail "-c did not write hola.o"
(cd b && "$CINCEL" -c hola.c) || fail "-c in another directory exited with $?"
cmp -s a/hola.o b/hola.o || fail "objects differ between directories"
grep -q 'cincel 0\.1\.0' a/hola.o || fail "the object does not name cincel"

TMPDIR="$tmp/t" "$CINCEL" a/hola.c -o hola || fail "linking exited with $?"
[ "$(./hola)" = "hola 6" ] || fail "./hola printed '$(./hola)'"
[ -z "$(ls -A t)" ] || fail "temporaries left in TMPDIR: $(ls -A t)"
"$CINCEL" a/hola.o -o hola2 || fail "linking the object exited with $?"
[ "$(./hola2)" = "hola 6" ] || fail "./hola2 printed the wrong text"

printf 'int main(void) { return undeclared; }\n' > bad.c
"$CINCEL" -S bad.c -o bad.s 2> /dev/null && fail "an invalid program was accepted"
[ -e bad.s ] && fail "-S left output after an error"
"$CINCEL" -c bad.c -o bad.o 2> /dev/null && fail "an invalid program was accepted by -c"
[ -e bad.o ] && fail "-c left output after an error"
TMPDIR="$tmp/t" "$CINCEL" bad.c -o bad 2> /dev/null && fail "an invalid program was linked"
[ -e bad ] && fail "linking left output after an error"
[ -z "$(ls -A t)" ] || fail "temporaries left after an error: $(ls -A t)"
exit 0
