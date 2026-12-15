# Skip classification of scripts/torture.py (vault/CONTRACT.md, section 7):
# synthetic files with each relevant dg- directive and each construct get
# the expected reason of the closed list, and files whose directives do not
# apply to x86_64 Linux at -O1 (or whose constructs are in scope) run.
set -u
fail() { echo "torture_reasons.sh: $*" >&2; exit 1; }
: "${TESTS_DIR:?TESTS_DIR must name the tests directory}"
torture="$TESTS_DIR/../scripts/torture.py"
[ -f "$torture" ] || fail "scripts/torture.py is missing"

tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT

# case NAME EXPECTED: writes the source from standard input to NAME.c and
# records the expected first word of the reason ("run": not skipped).
: > "$tmp/expected"
case_file() {
    cat > "$tmp/$1.c"
    printf '%s.c\t%s\n' "$1" "$2" >> "$tmp/expected"
}

case_file plain run <<'SRC'
int main(void) { return 0; }
SRC
case_file req_int128 int128 <<'SRC'
/* { dg-require-effective-target int128 } */
int main(void) { return 0; }
SRC
case_file req_trampolines nested-function <<'SRC'
/* { dg-require-effective-target trampolines } */
int main(void) { return 0; }
SRC
case_file req_label_values label-values <<'SRC'
/* { dg-require-effective-target label_values } */
int main(void) { return 0; }
SRC
case_file req_indirect_jumps label-values <<'SRC'
/* { dg-require-effective-target indirect_jumps } */
int main(void) { return 0; }
SRC
case_file req_untyped untyped-call <<'SRC'
/* { dg-require-effective-target untyped_assembly } */
int main(void) { return 0; }
SRC
case_file req_return_address return-address <<'SRC'
/* { dg-require-effective-target return_address } */
int main(void) { return 0; }
SRC
case_file req_expensive expensive <<'SRC'
/* { dg-require-effective-target run_expensive_tests } */
int main(void) { return 0; }
SRC
case_file req_unknown target-specific <<'SRC'
/* { dg-require-effective-target some_exotic_feature } */
int main(void) { return 0; }
SRC
case_file req_int32plus run <<'SRC'
/* { dg-require-effective-target int32plus } */
int main(void) { return 0; }
SRC
case_file do_target_int128 int128 <<'SRC'
/* { dg-do run { target int128 } } */
int main(void) { return 0; }
SRC
case_file skip_all_O1 target-specific <<'SRC'
/* { dg-skip-if "needs more optimization" { *-*-* } "-O1" "" } */
int main(void) { return 0; }
SRC
case_file skip_all_star target-specific <<'SRC'
/* { dg-skip-if "not here" { x86_64-*-* } { "*" } { "" } } */
int main(void) { return 0; }
SRC
case_file skip_other_target run <<'SRC'
/* { dg-skip-if "small memory" { "avr-*-*" } } */
int main(void) { return 0; }
SRC
case_file skip_not_x86 run <<'SRC'
/* { dg-skip-if "" { ! { i?86-*-* x86_64-*-* } } } */
int main(void) { return 0; }
SRC
case_file skip_freestanding run <<'SRC'
/* { dg-skip-if "requires io" { freestanding } } */
int main(void) { return 0; }
SRC
case_file skip_other_option run <<'SRC'
/* { dg-skip-if "frame pointer" { *-*-* } "-fomit-frame-pointer" "" } */
int main(void) { return 0; }
SRC
case_file skip_excluded run <<'SRC'
/* { dg-skip-if "" { *-*-* } { "*" } { "-O1" } } */
int main(void) { return 0; }
SRC
case_file sources multi-file <<'SRC'
/* { dg-additional-sources "other.c" } */
int main(void) { return 0; }
SRC
case_file vector vector-ext <<'SRC'
typedef int v4si __attribute__((vector_size(16)));
int main(void) { return 0; }
SRC
case_file i128 int128 <<'SRC'
int main(void) { __int128 x = 0; return (int)x; }
SRC
case_file cplx complex <<'SRC'
int main(void) { _Complex double z = 0; return (int)__real__ z; }
SRC
case_file nested nested-function <<'SRC'
int main(void)
{
  int k = 2;
  int add (int a) { return a + k; }
  return add (-2);
}
SRC
case_file labels label-values <<'SRC'
int main(void)
{
  void *p = &&out;
  goto *p;
out:
  return 0;
}
SRC
case_file logical_and run <<'SRC'
int main(void) { int a = 1, b = 0; return a && b; }
SRC
case_file asm_stmt inline-asm <<'SRC'
int main(void) { __asm__ volatile ("" ::: "memory"); return 0; }
SRC
case_file asm_label run <<'SRC'
extern int real_name (void) __asm__ ("other_name");
int main(void) { return 0; }
SRC
case_file asm_comment run <<'SRC'
/* This test used to need asm ("nop"); it no longer does. */
int main(void) { return 0; }
SRC
case_file apply untyped-call <<'SRC'
int f(void) { __builtin_apply ((void (*)()) 0, __builtin_apply_args (), 16); return 0; }
int main(void) { return 0; }
SRC
case_file retaddr return-address <<'SRC'
int main(void) { return __builtin_return_address (0) == 0; }
SRC
case_file sync atomic <<'SRC'
int x;
int main(void) { __sync_fetch_and_add (&x, 1); return 0; }
SRC
case_file mode mode-attr <<'SRC'
typedef int di __attribute__ ((mode (DI)));
int main(void) { return 0; }
SRC
case_file sso scalar-storage-order <<'SRC'
struct __attribute__((scalar_storage_order("big-endian"))) s { int a; };
int main(void) { return 0; }
SRC
case_file float128 float-ext <<'SRC'
int main(void) { _Float128 x = 0; return (int)x; }
SRC
case_file sjlj setjmp-builtin <<'SRC'
void *buf[5];
int main(void) { if (__builtin_setjmp (buf)) return 0; return 0; }
SRC
case_file in_string run <<'SRC'
int puts(const char *);
int main(void) { puts("__int128 vector_size asm goto *p"); return 0; }
SRC
case_file mode_option run <<'SRC'
/* { dg-additional-options "-std=gnu89" } */
int main() { return 0; }
SRC

(cd "$tmp" && python3 "$torture" classify ./*.c) > "$tmp/got" || fail "classify exited with $?"
sed 's/\t\([a-z0-9-]*\).*/\t\1/' "$tmp/got" | sort > "$tmp/got.codes"
sort "$tmp/expected" > "$tmp/expected.sorted"
diff "$tmp/expected.sorted" "$tmp/got.codes" > "$tmp/diff" || fail "reasons differ: $(cat "$tmp/diff")"

# Every reason printed is in the closed list of section 7.
cut -f2 "$tmp/got.codes" | sort -u | while read -r code; do
    case $code in
    run|vector-ext|int128|complex|nested-function|label-values|inline-asm|untyped-call|\
    return-address|atomic|mode-attr|scalar-storage-order|float-ext|setjmp-builtin|expensive|\
    target-specific|multi-file) ;;
    *) fail "reason outside the closed list: $code" ;;
    esac
done || exit 1

# The summary lines and TSV headers of section 6.
grep -q '"TORTURE-EXEC total=%d pass=%d fail=%d skip=%d"' "$torture" || fail "no TORTURE-EXEC line"
grep -q '"TORTURE-COMPILE total=%d pass=%d crash=%d' "$torture" || fail "no TORTURE-COMPILE line"
grep -q 'test\\tstatus\\treason\\tflags' "$torture" || fail "no TSV header"
exit 0
