# Assembly with the preprocessor (vault/CONTRACT.md, section 2.4): .S files
# are preprocessed (macros, #include, #if, -D) and then assembled, alone or
# with C units; -x assembler-with-cpp does the same for another extension,
# -E stops after preprocessing, and plain .s is not preprocessed.
set -u
fail() { echo "asm_cpp.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1

cat > consts.h <<'SRC'
#define ANSWER 42
SRC
cat > answer.S <<'SRC'
#include "consts.h"
#ifndef SCALE
#define SCALE 1
#endif
#define FUNC(name) .globl name; .type name, @function; name:
	.text
FUNC(asm_answer)
	movl $(ANSWER * SCALE), %eax
	ret
	.section .note.GNU-stack,"",@progbits
SRC
cat > main.c <<'SRC'
int asm_answer(void);
int main(int argc, char **argv) { return asm_answer() != (argc > 1 ? 84 : 42); }
SRC

"$CINCEL" main.c answer.S -o p1 || fail "linking main.c answer.S failed"
./p1 || fail "p1 returned $?"

"$CINCEL" -DSCALE=2 main.c answer.S -o p2 || fail "-D with .S failed"
./p2 x || fail "-DSCALE=2 was not applied"

"$CINCEL" -c answer.S -o answer.o || fail "-c answer.S failed"
"$CINCEL" main.c answer.o -o p3 || fail "linking answer.o failed"
./p3 || fail "p3 returned $?"

"$CINCEL" -E answer.S -o answer.i || fail "-E answer.S failed"
grep -q 'movl.*42.*\*.*1.*%eax' answer.i || fail "-E answer.S: $(cat answer.i)"
if grep -q '#include\|#define' answer.i; then fail "-E left directives"; fi

cp answer.S answer.asm
"$CINCEL" -x assembler-with-cpp -c answer.asm -o answer2.o ||
    fail "-x assembler-with-cpp failed"
"$CINCEL" main.c answer2.o -o p4 || fail "linking answer2.o failed"
./p4 || fail "p4 returned $?"

# A .s file goes to as untouched: the macro is not expanded and as rejects it.
cp answer.S raw.s
"$CINCEL" -c raw.s -o raw.o 2> err && fail ".s was preprocessed"
[ -e raw.o ] && fail "a failed assembly left raw.o"
exit 0
