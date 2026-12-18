# The -O1 register allocator (vault/CONTRACT.md, sections 2.7, 2.8 and 4.3):
# a leaf function and one that keeps values across a call use no stack
# slot, the second saves only the callee-saved registers it uses (with
# push and pop, not %rbp slots) and every return pops them, coalescing
# leaves no move of a register to itself, more live values than registers
# do spill, a function that calls setjmp keeps its slots, -O0 is
# unchanged in kind, and the assembly of the register allocation tests of
# tests/c is the same on repeated runs, in another directory and at -O2.
set -u
fail() { echo "regalloc_asm.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
here=$(cd "$(dirname "$0")" && pwd) || exit 1
cdir=$(cd "$here/../c" && pwd) || exit 1
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/a" "$tmp/b" || exit 1

for src in "$cdir"/ra_*.c; do
    name=$(basename "$src" .c)
    cp "$src" "$tmp/a/$name.c" || exit 1
    cp "$src" "$tmp/b/$name.c" || exit 1
    (cd "$tmp/a" && "$CINCEL" -O1 -S "$name.c" -o "$name.1.s") ||
        fail "$name: compilation exited with $?"
    (cd "$tmp/a" && "$CINCEL" -O1 -S "$name.c" -o "$name.2.s") ||
        fail "$name: second compilation exited with $?"
    (cd "$tmp/a" && "$CINCEL" -O2 -S "$name.c" -o "$name.O2.s") ||
        fail "$name: compilation at -O2 exited with $?"
    (cd "$tmp/b" && "$CINCEL" -O1 -S "$name.c" -o "$name.1.s") ||
        fail "$name: compilation in another directory exited with $?"
    cmp -s "$tmp/a/$name.1.s" "$tmp/a/$name.2.s" || fail "$name: two runs differ"
    cmp -s "$tmp/a/$name.1.s" "$tmp/b/$name.1.s" || fail "$name: output depends on the directory"
    cmp -s "$tmp/a/$name.1.s" "$tmp/a/$name.O2.s" || fail "$name: -O1 and -O2 differ"
done

cat > "$tmp/p.c" <<'EOF'
#include <setjmp.h>
int other(int);
int leaf(int a, int b, int c)
{
    return a * b + c;
}
long keep(long x)
{
    long y = x * 3;
    return other((int)x) + y;
}
long pressure(long x)
{
    long a0 = x + 1, a1 = x * 2, a2 = x ^ 3, a3 = x - 4, a4 = x * 5, a5 = x | 6, a6 = x + 7;
    long a7 = x * 8, a8 = x ^ 9, a9 = x - 10, b0 = x * 11, b1 = x | 12, b2 = x + 13;
    long b3 = x * 14, b4 = x ^ 15, b5 = x - 16, b6 = x * 17, b7 = x | 18, b8 = x + 19;
    return a0 * b8 + a1 * b7 + a2 * b6 + a3 * b5 + a4 * b4 + a5 * b3 + a6 * b2 + a7 * b1 +
           a8 * b0 + a9;
}
static jmp_buf env;
int with_setjmp(int n)
{
    int k = n * 3;
    if (setjmp(env))
        return k;
    return k + other(k);
}
EOF
(cd "$tmp" && "$CINCEL" -O1 -S p.c -o p1.s) || fail "-O1 exited with $?"
(cd "$tmp" && "$CINCEL" -O0 -S p.c -o p0.s) || fail "-O0 exited with $?"
func() { sed -n "/^$1:\$/,/\\.size	$1,/p" "$tmp/$2"; }

func leaf p1.s | grep -q 'leaf' || fail "no function leaf in the -O1 output"
func leaf p1.s | grep -q '(%rbp)' && fail "leaf() uses a stack slot at -O1"
func leaf p1.s | grep -q 'subq	\$[0-9]*, %rsp' && fail "leaf() has a frame at -O1"
func leaf p0.s | grep -q '(%rbp)' || fail "leaf() lost its stack slots at -O0"

func keep p1.s | grep -q '(%rbp)' && fail "keep() uses a stack slot at -O1"
pushes=$(func keep p1.s | grep -Ec 'pushq	%r(bx|1[2-5])$')
pops=$(func keep p1.s | grep -Ec 'popq	%r(bx|1[2-5])$')
rets=$(func keep p1.s | grep -c '^	ret$')
[ "$rets" -ge 1 ] || fail "keep() has no ret"
[ "$pushes" -ge 1 ] || fail "keep() saves no callee-saved register for the value live across the call"
[ "$pops" -eq $((pushes * rets)) ] ||
    fail "keep() pushes $pushes registers and pops $pops at $rets returns"
func keep p1.s | grep -q '%rbx' || fail "keep() does not use %rbx, the first callee-saved register"

for f in leaf keep; do
    func "$f" p1.s | grep -Eq 'mov[lq]	%([a-z0-9]+), %\1$' &&
        fail "$f() keeps a move of a register to itself"
done

func pressure p1.s | grep -q '(%rbp)' ||
    fail "pressure() keeps 20 values in 14 registers without spilling"
func with_setjmp p1.s | grep -q '(%rbp)' || fail "a function that calls setjmp lost its slots at -O1"
exit 0
