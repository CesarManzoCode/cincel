# Assembly forms of vault/CONTRACT.md, section 2.7, for floating point,
# variadic definitions and thread-local storage: local-exec (@tpoff from
# %fs:0) for an object of the unit and initial-exec (@gottpoff) for one of
# another unit, .tdata and .tbss; SSE scalar instructions with constants
# in .rodata and the parity flag in comparisons; long double through the
# x87 (fldt/fstpt) with the control word saved and restored around a
# conversion to an integer; the register save area of a variadic
# function; and the output stays the same between runs.
set -u
fail() { echo "codegen_abi.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1

cat > forms.c <<'SRC'
#include <stdarg.h>
_Thread_local int mine = 4;
_Thread_local int zero_tls;
extern _Thread_local int theirs;
int read_tls(void) { return mine + zero_tls + theirs; }
double scale(double x, float y) { return x * 1.5 + y; }
int less(double a, double b) { return a < b; }
int same(double a, double b) { return a == b; }
long double ladd(long double a, long double b) { return a + b; }
long to_long(long double x) { return (long)x; }
unsigned long to_ulong(double x) { return (unsigned long)x; }
double neg(double x) { return -x; }
int vsum(int n, ...)
{
    va_list ap;
    va_start(ap, n);
    int s = 0;
    while (n--)
        s += va_arg(ap, int);
    va_end(ap);
    return s;
}
SRC

"$CINCEL" -S forms.c -o forms.s || fail "-S exited with $?"
s=forms.s
grep -q 'mine@tpoff' "$s" || fail "no local-exec access (@tpoff) to a TLS object of the unit"
grep -q '%fs:0' "$s" || fail "the thread pointer is not read from %fs:0"
grep -q 'theirs@gottpoff(%rip)' "$s" || fail "no initial-exec access (@gottpoff) to an external TLS object"
grep -q '\.tdata' "$s" || fail "no .tdata section"
grep -q '\.tbss' "$s" || fail "no .tbss section"
grep -q '@tls_object' "$s" || fail "TLS objects are not typed tls_object"
grep -q 'mulsd' "$s" || fail "no SSE multiplication"
grep -q 'cvtss2sd' "$s" || fail "no float to double conversion"
grep -q 'ucomisd' "$s" || fail "no unordered comparison"
grep -Eq 'set(np|p)' "$s" || fail "== does not read the parity flag"
grep -q 'fldt' "$s" || fail "no x87 load"
grep -q 'fstpt\|faddp' "$s" || fail "no x87 arithmetic"
grep -q 'fnstcw' "$s" || fail "the control word is not saved before fistp"
[ "$(grep -c 'fldcw' "$s")" -ge 2 ] || fail "the control word is not restored"
grep -q 'fistpll' "$s" || fail "no x87 conversion to a 64-bit integer"
grep -q 'cvttsd2si' "$s" || fail "no truncating SSE conversion"
grep -q 'xorps' "$s" || fail "negation is not a sign mask"
grep -q '\.LCF' "$s" || fail "no constants in .rodata"
grep -q '%xmm7' "$s" || fail "the register save area does not hold %xmm7"
grep -q '%r9' "$s" || fail "the register save area does not hold %r9"

"$CINCEL" -S forms.c -o again.s || fail "second -S exited with $?"
cmp -s forms.s again.s || fail "two runs differ"
"$CINCEL" -c forms.c -o forms.o || fail "-c exited with $?"
exit 0
