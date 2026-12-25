# Copy propagation between variables kept in memory (vault/CONTRACT.md,
# section 4.3, step 3; propagate_memory_copies in src/opt_copy.c): after
# `x = y` on both branches of an if, with y set to a different value on
# each, x and y hold the same value at the join, so -O1 loads one of the
# two static variables once and passes it as both arguments. When a
# branch writes y again after the copy, both are still loaded. The
# programs also run and return the expected values.
set -u
fail() { echo "opt_mem_copy.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT

cat > "$tmp/p.c" <<'EOF'
int callee(int a, int b) { return a + b; }
int same(int flag)
{
    static int x;
    static int y;
    if (flag) {
        y = 20;
        x = y;
    } else {
        y = 100;
        x = y;
    }
    return callee(x, y);
}
int differ(int flag)
{
    static int u;
    static int v;
    if (flag) {
        v = 20;
        u = v;
        v = 3;
    } else {
        v = 100;
        u = v;
    }
    return callee(u, v);
}
int main(void)
{
    if (same(0) != 200 || same(1) != 40)
        return 1;
    if (differ(0) != 200 || differ(1) != 23)
        return 2;
    return 0;
}
EOF

(cd "$tmp" && "$CINCEL" -O1 -S p.c -o p.s) || fail "-O1 -S exited with $?"

tab=$(printf '\t')
# the body of function $1
body() {
    sed -n "/^$1:/,/^$tab\.size/p" "$tmp/p.s"
}
# loads of a variable whose name starts with $2 into a register, in $1
loads() {
    body "$1" | grep -c "^${tab}mov[a-z]*${tab}$2[.0-9]*(%rip), %"
}

nx=$(loads same x)
ny=$(loads same y)
[ $((nx + ny)) -eq 1 ] ||
    fail "same() loads x $nx and y $ny times, expected one load: $(body same)"
nu=$(loads differ u)
nv=$(loads differ v)
[ "$nu" -eq 1 ] && [ "$nv" -eq 1 ] ||
    fail "differ() loads u $nu and v $nv times, expected one each: $(body differ)"

(cd "$tmp" && "$CINCEL" -O1 p.c -o prog) || fail "linking exited with $?"
"$tmp/prog" || fail "the program exited with $?"
exit 0
