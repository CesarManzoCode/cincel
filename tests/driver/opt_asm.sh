# What the -O1 optimizer leaves in the assembly (vault/CONTRACT.md,
# sections 2.8 and 4.3, steps 2 to 5 and 8), in the way the chapter 19
# tests of writing-a-c-compiler-tests look at it: a function that computes
# a constant through locals, a phi node and a switch is only `mov $k, %eax`
# and the frame; a branch on a constant leaves no call, jump or label;
# the value stored to a global is returned without reading it back; a
# store to a local after its last read is gone, also when the local
# escaped to a call before; a store whose address is compared with null
# is gone; volatile stores all stay; a branch on a register tests it with
# test, not cmp $0; and every function compiles with -fverify-ssa, the
# same on repeated runs and at -O2.
set -u
fail() { echo "opt_asm.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT

cat > "$tmp/p.c" <<'EOF'
int callee(int *);
int sink(int);
static int glob;
int fold_target(void)
{
    int a = 6, b = 7, s;
    if (a > b)
        s = a * b;
    else
        s = b * a;
    switch (s - 40) {
    case 2:
        return s + 1;
    default:
        return 0;
    }
}
int unreachable_target(void)
{
    int k = 0;
    if (k * 5)
        return sink(1);
    return 7;
}
int global_target(void)
{
    glob = 10;
    return glob;
}
int dead_store_target(void)
{
    int x = 10;
    callee(&x);
    int y = x;
    x = 50;
    return y;
}
int null_compare_target(void)
{
    int x = 4;
    int *p = &x;
    return p == 0;
}
void volatile_target(void)
{
    volatile int v;
    v = 11;
    v = 12;
}
int branch_target(int a)
{
    if (a)
        return sink(a);
    return 3;
}
EOF

(cd "$tmp" && "$CINCEL" -O1 -fverify-ssa -S p.c -o p.s) || fail "compilation exited with $?"
(cd "$tmp" && "$CINCEL" -O1 -S p.c -o again.s) || fail "second compilation exited with $?"
(cd "$tmp" && "$CINCEL" -O2 -S p.c -o p2.s) || fail "compilation at -O2 exited with $?"
cmp -s "$tmp/p.s" "$tmp/again.s" || fail "two runs differ"
cmp -s "$tmp/p.s" "$tmp/p2.s" || fail "-O1 and -O2 differ"

tab=$(printf '\t')
# the body of function $1, without the frame setup and teardown
body() {
    sed -n "/^$1:/,/^$tab\.size/p" "$tmp/p.s" | sed '1d;$d' |
        grep -v -e "^${tab}pushq$tab%rbp" -e "^${tab}movq$tab%rsp, %rbp" \
            -e "^${tab}subq$tab\\\$[0-9]*, %rsp" -e "^${tab}leave" -e "^${tab}ret"
}

out=$(body fold_target)
[ "$out" = "$(printf '\tmovl\t$43, %%eax')" ] ||
    fail "fold_target() is not a single mov of 43: $out"
out=$(body unreachable_target)
[ "$out" = "$(printf '\tmovl\t$7, %%eax')" ] ||
    fail "unreachable_target() kept code: $out"
body global_target | grep -q 'glob.*, %' && fail "global_target() reads glob back"
body global_target | grep -q '\$10, %eax' || fail "global_target() does not return 10 directly"
body dead_store_target | grep -q '\$50' && fail "dead_store_target() kept the dead store of 50"
body dead_store_target | grep -q '\$10' || fail "dead_store_target() lost the live store of 10"
body null_compare_target | grep -q '\$4' && fail "null_compare_target() kept the store of 4"
body volatile_target | grep -q '\$11' || fail "volatile_target() lost the first volatile store"
body volatile_target | grep -q '\$12' || fail "volatile_target() lost the second volatile store"
body branch_target | grep -q "cmp[lq]*$tab\\\$0," && fail "branch_target() compares with cmp \$0"
body branch_target | grep -q 'test' || fail "branch_target() has no test"
for f in fold_target unreachable_target global_target; do
    body "$f" | grep -q '^\.L' && fail "$f() has a block label"
done
exit 0
