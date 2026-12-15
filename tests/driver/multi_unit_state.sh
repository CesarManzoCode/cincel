# Several translation units in one run (the preprocessor, parser and driver
# state of one unit is released before the next; vault/CONTRACT.md, section
# 6, sanitize.sh): two units that include the same header, define the same
# macro differently and use the same block-scope names compile and link
# together, with -c naming the objects after the inputs.
set -u
fail() { echo "multi_unit_state.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler}"

cat > common.h <<'SRC'
#pragma once
#define TWICE(x) ((x) * 2)
int helper(int);
SRC
cat > a.c <<'SRC'
#include "common.h"
#include "common.h"
#define BASE 20
int helper(int v) { static int calls; calls++; return TWICE(v) + BASE + calls - 1; }
SRC
cat > b.c <<'SRC'
#include "common.h"
#define BASE 1
int main(void) { static int calls; calls = BASE; return helper(calls) == 22 ? 0 : 1; }
SRC

"$CINCEL" a.c b.c -o prog || fail "linking two units failed"
./prog || fail "the program of two units exited with $?"
"$CINCEL" -c a.c b.c || fail "-c with two units failed"
[ -f a.o ] && [ -f b.o ] || fail "-c did not write a.o and b.o"
"$CINCEL" -S a.c b.c || fail "-S with two units failed"
[ -f a.s ] && [ -f b.s ] || fail "-S did not write a.s and b.s"
"$CINCEL" -MD -c a.c b.c || fail "-MD with two units failed"
[ -f a.d ] && [ -f b.d ] || fail "-MD did not write a.d and b.d"
grep -q 'common.h' b.d || fail "b.d does not list common.h"
exit 0
