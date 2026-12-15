# -fdump-ir with -S writes the IR that passed the verifier where the
# assembly would go (vault/CONTRACT.md, sections 2.8 and 4.2): every
# lowering test of tests/c lowers and verifies, the output does not depend
# on the working directory or on repeated runs, and the expected IR forms
# appear (jump tables, comparison chains, VLA allocation and release).
set -u
fail() { echo "ir_dump.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
here=$(cd "$(dirname "$0")" && pwd) || exit 1
cdir=$(cd "$here/../c" && pwd) || exit 1
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/a" "$tmp/b" || exit 1

for src in "$cdir"/lower_*.c; do
    name=$(basename "$src" .c)
    cp "$src" "$tmp/a/$name.c" || exit 1
    cp "$src" "$tmp/b/$name.c" || exit 1
    (cd "$tmp/a" && "$CINCEL" -S -fdump-ir "$name.c" -o "$name.ir") ||
        fail "$name: lowering exited with $?"
    (cd "$tmp/a" && "$CINCEL" -S -fdump-ir "$name.c" -o "$name.2.ir") ||
        fail "$name: second lowering exited with $?"
    (cd "$tmp/b" && "$CINCEL" -S -fdump-ir "$name.c" -o "$name.ir") ||
        fail "$name: lowering in another directory exited with $?"
    cmp -s "$tmp/a/$name.ir" "$tmp/a/$name.2.ir" || fail "$name: two runs differ"
    cmp -s "$tmp/a/$name.ir" "$tmp/b/$name.ir" || fail "$name: output depends on the directory"
    grep -q '^func @main(' "$tmp/a/$name.ir" || fail "$name: no IR for main"
done

ir="$tmp/a"
grep -q '^func @sparse(' "$ir/lower_switch.ir" || fail "sparse() was not lowered"
sed -n '/^func @sparse(/,/^}/p' "$ir/lower_switch.ir" | grep -q 'switch' &&
    fail "a sparse switch became a jump table"
sed -n '/^func @dense(/,/^}/p' "$ir/lower_switch.ir" | grep -q 'switch %' ||
    fail "a dense switch did not become a jump table"
grep -q 'alloca' "$ir/lower_vla.ir" || fail "no alloca for a VLA"
grep -q 'spsave' "$ir/lower_vla.ir" || fail "no stack pointer save for a VLA"
grep -q 'sprestore' "$ir/lower_vla.ir" || fail "no stack pointer restore for a VLA"
sed -n '/^func @forward_out_of_vla(/,/^}/p' "$ir/lower_goto.ir" | grep -q 'sprestore' ||
    fail "a goto out of a VLA scope does not release it"
grep -q '^data @arr size 40 align 16 data {' "$ir/lower_static_init.ir" ||
    fail "arr is not initialized data"
grep -q 'reloc 0 @arr+12' "$ir/lower_static_init.ir" || fail "no relocation for &arr[3]"
grep -q 'reloc 0 @arr+28' "$ir/lower_static_init.ir" || fail "no relocation for &arr[9] - 2"
grep -q '^data @tent size 4 align 4 bss' "$ir/lower_static_init.ir" ||
    fail "a tentative definition is not zero-filled data"
grep -q '^data @tl_value size 4 align 4 tdata' "$ir/lower_static_init.ir" ||
    fail "a thread-local object is not in tdata"
grep -q '^data @counter\.[0-9]* size 4 align 4 data local' "$ir/lower_static_init.ir" ||
    fail "a block-scope static has no local data"
grep -q '^data @\.L\.str\.0 ' "$ir/lower_static_init.ir" || fail "no pooled string literal"
grep -q 'call @make_large(.*) -> mem' "$ir/lower_struct_return.ir" ||
    fail "a structure result is not returned through memory"
grep -q 'va_arg %[0-9]*, struct large -> ' "$ir/lower_struct_return.ir" ||
    fail "va_arg of a structure does not copy to memory"
exit 0
