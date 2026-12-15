# Make-style dependencies with several units and with compilation
# (vault/CONTRACT.md, section 2.4): -M over two files gives two rules; -MD
# and -MMD write x.d next to the object while compiling, -MF names it, and
# -MT/-MP work with -c.
set -u
fail() { echo "deps_units.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1

printf '#define A 1\n' > a.h
printf '#define B 2\n' > b.h
printf '#include "a.h"\n#include <stdio.h>\nint fa(void) { return A; }\n' > a.c
printf '#include "b.h"\nint fa(void);\nint main(void) { return fa() + B != 3; }\n' > b.c

"$CINCEL" -M a.c b.c > m || fail "-M a.c b.c failed"
grep -q '^a\.o: a\.c' m || fail "no rule for a.o: $(cat m)"
grep -q '^b\.o: b\.c' m || fail "no rule for b.o: $(cat m)"
grep -q 'stdio\.h' m || fail "-M omits system headers: $(cat m)"

"$CINCEL" -MM a.c b.c > mm || fail "-MM failed"
if grep -q 'stdio\.h' mm; then fail "-MM lists system headers"; fi
grep -q 'a\.h' mm && grep -q 'b\.h' mm || fail "-MM: $(cat mm)"

mkdir obj
"$CINCEL" -MD -c a.c -o obj/a.o || fail "-MD -c failed"
[ -f obj/a.o ] || fail "-MD -c wrote no object"
[ -f obj/a.d ] || fail "-MD did not write obj/a.d: $(ls obj)"
grep -q '^obj/a\.o:' obj/a.d || fail "obj/a.d target: $(cat obj/a.d)"
grep -q 'stdio\.h' obj/a.d || fail "-MD omits system headers"

"$CINCEL" -MMD -MP -MT custom -MF deps.d -c b.c -o b.o || fail "-MMD -MP -MT -MF -c failed"
grep -q '^custom: b\.c' deps.d || fail "deps.d: $(cat deps.d)"
grep -qx 'b\.h:' deps.d || fail "-MP: no phony target in deps.d"

# Linking several units with -MMD writes one file per unit.
"$CINCEL" -MMD a.c b.c -o prog || fail "-MMD while linking failed"
./prog || fail "prog returned $?"
[ -f a.d ] && [ -f b.d ] || fail "-MMD while linking: $(ls)"
exit 0
