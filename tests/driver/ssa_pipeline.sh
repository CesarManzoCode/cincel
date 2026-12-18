# The -O1 pipeline (vault/CONTRACT.md, sections 2.8, 4.2 and 4.3): every
# SSA test of tests/c compiles with the verifier between passes
# (-fverify-ssa) and gives the same assembly on repeated runs and in
# another directory; -fdump-ssa shows phi nodes and no stack slot for
# promoted scalars, a function that calls setjmp keeps its slots and has
# no phi node, a volatile local and one whose address escapes stay in
# memory, and -fdump-ir at -O1 shows the IR after leaving SSA (no phi).
set -u
fail() { echo "ssa_pipeline.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
here=$(cd "$(dirname "$0")" && pwd) || exit 1
cdir=$(cd "$here/../c" && pwd) || exit 1
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/a" "$tmp/b" || exit 1

for src in "$cdir"/ssa_*.c; do
    name=$(basename "$src" .c)
    cp "$src" "$tmp/a/$name.c" || exit 1
    cp "$src" "$tmp/b/$name.c" || exit 1
    for lvl in -O1 -O2 -Os; do
        (cd "$tmp/a" && "$CINCEL" "$lvl" -fverify-ssa -S "$name.c" -o "$name$lvl.s") ||
            fail "$name $lvl: compilation exited with $?"
    done
    (cd "$tmp/a" && "$CINCEL" -O1 -S "$name.c" -o "$name.2.s") ||
        fail "$name: second compilation exited with $?"
    (cd "$tmp/b" && "$CINCEL" -O1 -S "$name.c" -o "$name-O1.s") ||
        fail "$name: compilation in another directory exited with $?"
    cmp -s "$tmp/a/$name-O1.s" "$tmp/a/$name.2.s" || fail "$name: two runs differ"
    cmp -s "$tmp/a/$name-O1.s" "$tmp/b/$name-O1.s" || fail "$name: output depends on the directory"
    cmp -s "$tmp/a/$name-O1.s" "$tmp/a/$name-O2.s" || fail "$name: -O1 and -O2 differ"
done

cat > "$tmp/p.c" <<'EOF'
#include <setjmp.h>
int sink(int *);
int loop(int n)
{
    int s = 0;
    for (int i = 0; i < n; i++)
        s += i;
    return s;
}
int keep_volatile(int n)
{
    volatile int v = n;
    return v + 1;
}
int escapes(int n)
{
    int e = n;
    return sink(&e) + e;
}
static jmp_buf env;
int with_setjmp(int n)
{
    int k = n;
    if (setjmp(env))
        return k;
    k++;
    return k;
}
EOF
(cd "$tmp" && "$CINCEL" -O1 -fverify-ssa -S -fdump-ssa p.c -o p.ssa) ||
    fail "-fdump-ssa exited with $?"
func() { sed -n "/^func @$1(/,/^}/p" "$tmp/$2"; }
func loop p.ssa | grep -q ' = phi ' || fail "loop() has no phi node"
func loop p.ssa | grep -q 'slot ' && fail "loop() kept a stack slot"
func loop p.ssa | grep -q 'load\.' && fail "loop() kept a load"
func keep_volatile p.ssa | grep -q 'volatile' || fail "a volatile local lost its volatile accesses"
func escapes p.ssa | grep -q 'slotaddr' || fail "a local whose address escapes was promoted"
func with_setjmp p.ssa | grep -q 'phi' && fail "a function that calls setjmp went through SSA"
func with_setjmp p.ssa | grep -q 'slotaddr' || fail "a function that calls setjmp lost its slots"

(cd "$tmp" && "$CINCEL" -O1 -fverify-ssa -S -fdump-ir p.c -o p.ir) ||
    fail "-fdump-ir at -O1 exited with $?"
grep -q 'phi' "$tmp/p.ir" && fail "-fdump-ir at -O1 still has phi nodes"
func loop p.ir | grep -q 'copy' || fail "leaving SSA left no copies in loop()"
(cd "$tmp" && "$CINCEL" -O0 -S -fdump-ssa p.c -o p0.ir) || fail "-fdump-ssa at -O0 exited with $?"
grep -q 'phi' "$tmp/p0.ir" && fail "-O0 built SSA"
exit 0
