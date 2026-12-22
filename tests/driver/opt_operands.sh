# Operands of the -O1 code (vault/CONTRACT.md, section 4.3, steps 6 to 8;
# src/mir_fold.c, the local alias of src/ir.c, peep_lea of src/opt_peep.c
# and the small copies of src/x86.c): a variable defined in the unit, not
# weak, has a label .Llocal.<name> at its definition and -O1 reads it
# through that label, directly; a weak or undefined variable is still read
# through the GOT, and -O0 reaches every non-static variable through the
# GOT; a sum of two registers or of a register and a constant is one lea;
# a struct of 24 bytes is copied with moves, not rep movsb; two reads of a
# volatile variable stay two loads; and a char passed twice is widened
# once. The program also links and runs.
set -u
fail() { echo "opt_operands.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT

cat > "$tmp/p.c" <<'EOF'
int g = 5;
__attribute__((weak)) int wk = 6;
extern int ext;
volatile int vv = 7;
struct S { long x, y, z; };
int read_g(void) { return g; }
int read_wk(void) { return wk; }
int read_ext(void) { return ext; }
int add_regs(int a, int b) { return a + b; }
long add_const(long a) { return a + 40; }
void copy_s(struct S *d, struct S *s) { *d = *s; }
int twice(void) { return vv + vv; }
int callee(int a, int b) { return a == b; }
int pass_char(signed char c) { return callee(c, c); }
EOF
cat > "$tmp/main.c" <<'EOF'
struct S { long x, y, z; };
int ext = 9;
int read_g(void);
int read_wk(void);
int read_ext(void);
int add_regs(int, int);
long add_const(long);
void copy_s(struct S *, struct S *);
int twice(void);
int pass_char(signed char);
int main(void)
{
    struct S a = {1, 2, 3}, b = {0, 0, 0};
    copy_s(&b, &a);
    if (read_g() != 5 || read_wk() != 6 || read_ext() != 9)
        return 1;
    if (add_regs(3, 4) != 7 || add_const(2) != 42)
        return 2;
    if (b.x != 1 || b.y != 2 || b.z != 3)
        return 3;
    if (twice() != 14 || pass_char(-3) != 1)
        return 4;
    return 0;
}
EOF

(cd "$tmp" && "$CINCEL" -O1 -S p.c -o p.s) || fail "-O1 -S exited with $?"
(cd "$tmp" && "$CINCEL" -O0 -S p.c -o p0.s) || fail "-O0 -S exited with $?"

tab=$(printf '\t')
# the body of function $1 in file $2
body() {
    sed -n "/^$1:/,/^$tab\.size/p" "$tmp/$2"
}

grep -q '^\.Llocal\.g:$' "$tmp/p.s" || fail "g has no local label"
grep -q '^\.Llocal\.wk:$' "$tmp/p.s" && fail "the weak wk has a local label"
body read_g p.s | grep -q '\.Llocal\.g(%rip)' || fail "read_g() does not read g through its local label"
body read_g p.s | grep -q 'GOTPCREL' && fail "read_g() goes through the GOT"
body read_wk p.s | grep -q 'wk@GOTPCREL(%rip)' || fail "read_wk() does not go through the GOT"
body read_ext p.s | grep -q 'ext@GOTPCREL(%rip)' || fail "read_ext() does not go through the GOT"
body read_g p0.s | grep -q 'g@GOTPCREL(%rip)' || fail "-O0 read_g() does not go through the GOT"
body add_regs p.s | grep -q "^${tab}leal$tab(%rdi,%rsi,1), %eax\$" ||
    fail "add_regs() is not one leal: $(body add_regs p.s)"
body add_const p.s | grep -q "^${tab}leaq${tab}40(%rdi), %rax\$" ||
    fail "add_const() is not one leaq: $(body add_const p.s)"
body copy_s p.s | grep -q 'rep' && fail "copy_s() uses rep movsb"
[ "$(body twice p.s | grep -c 'vv(%rip)')" -eq 2 ] || fail "twice() does not load vv twice"
[ "$(body pass_char p.s | grep -c 'movsb')" -eq 1 ] || fail "pass_char() widens c more than once"

(cd "$tmp" && "$CINCEL" -O1 p.c main.c -o prog) || fail "linking exited with $?"
"$tmp/prog" || fail "the program exited with $?"
exit 0
