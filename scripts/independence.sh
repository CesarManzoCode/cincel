#!/bin/sh
# Independence (vault/CONTRACT.md, sections 1, 2.3, 2.9 and 6):
# - ldd of the binary lists only libc.so.6, the loader and linux-vdso;
# - there is no .gitmodules;
# - no code of another compiler is versioned;
# - the tools cincel runs, recorded by wrappers placed in front of every
#   program of PATH, are exactly the ones declared in the README: as and ld.
# Exit: 0 pass, 1 fail, 77 missing system tool.
set -u
HARNESS=independence.sh
. "$(dirname -- "$0")/lib.sh"
need ldd git as ld

work="$VERIFY/independence"
rm -rf "$work" && mkdir -p "$work" || exit 1

# 1. Dynamic dependencies.
ldd "$CINCEL" > "$work/ldd.txt" 2>&1 || die "ldd exited with $?: $(cat "$work/ldd.txt")"
extra=$(sed -e 's/^[[:space:]]*//' -e 's/[[:space:]].*$//' "$work/ldd.txt" \
    | grep -v -E '^(linux-vdso\.so\.1|libc\.so\.6|/lib64/ld-linux-x86-64\.so\.2|/.*/ld-linux-x86-64\.so\.2|ld-linux-x86-64\.so\.2)$')
[ -z "$extra" ] || die "the binary depends on: $extra"
grep -q 'libc\.so\.6' "$work/ldd.txt" || die "the binary is not linked against libc.so.6"

# 2. No submodules.
[ -e "$ROOT/.gitmodules" ] && die ".gitmodules exists"

# 3. No code of other compilers in the versioned files.
git -C "$ROOT" ls-files > "$work/files.txt" || die "git ls-files exited with $?"
grep -E '(^|/)(\.cache|llvm|clang|gcc|tcc|tinycc|chibicc|slimcc|cproc|kefir|qbe|ccc)(/|$)' \
    "$work/files.txt" > "$work/foreign-paths.txt"
[ -s "$work/foreign-paths.txt" ] && die "versioned paths of other compilers: $(head -3 "$work/foreign-paths.txt")"
: > "$work/foreign-code.txt"
grep -E '\.(c|h|S|s|py|sh)$|^Makefile$|^scripts/c-testsuite/|^scripts/wacc/' "$work/files.txt" \
    | grep -v -x 'scripts/independence.sh' \
    | while IFS= read -r f; do
        grep -l -E 'Free Software Foundation|Fabrice Bellard|Rui Ueyama|LLVM Exceptions|Quentin Carbonneaux|Apache License|GNU General Public License' \
            "$ROOT/$f" >> "$work/foreign-code.txt" 2> /dev/null
    done
[ -s "$work/foreign-code.txt" ] && die "files with the notice of another project: $(head -3 "$work/foreign-code.txt")"

# 4. Tools run by cincel. Every program found in PATH gets a wrapper that
# records its name and runs the real one; cincel then sees only the wrappers.
declared=$(sed -n '/^## Herramientas externas/,/^## /p' "$ROOT/README.md" \
    | sed -n 's/^- `\([^`]*\)`.*/\1/p' | sort -u | tr '\n' ' ')
[ "$declared" = "as ld " ] || die "the README declares '$declared', the contract says 'as ld'"

wrap="$work/path"
calls="$work/calls.txt"
mkdir -p "$wrap" || exit 1
: > "$calls"
old_ifs=$IFS
IFS=:
for dir in $PATH; do
    IFS=$old_ifs
    [ -d "$dir" ] || continue
    for prog in "$dir"/*; do
        name=${prog##*/}
        [ -f "$prog" ] && [ -x "$prog" ] || continue
        [ -e "$wrap/$name" ] && continue
        case $name in *[!A-Za-z0-9._+-]*) continue ;; esac
        printf '#!/bin/sh\necho %s >> "%s"\nexec "%s" "$@"\n' "$name" "$calls" "$prog" > "$wrap/$name"
        chmod +x "$wrap/$name"
    done
done
IFS=$old_ifs

prog="$work/prog"
mkdir -p "$prog" || exit 1
cat > "$prog/main.c" <<'SRC'
#include <stdio.h>
int helper(void);
int main(void) { printf("%d\n", helper()); return 0; }
SRC
cat > "$prog/helper.c" <<'SRC'
int helper(void) { return 42; }
SRC
cat > "$prog/start.S" <<'SRC'
#define VALUE 7
    .text
    .globl seven
seven:
    movl $VALUE, %eax
    ret
    .section .note.GNU-stack,"",@progbits
SRC
(
    cd "$prog" || exit 1
    PATH=$wrap
    export PATH
    "$CINCEL" -E main.c -o main.i || exit 1
    "$CINCEL" -S main.c -o main.s || exit 1
    "$CINCEL" -c helper.c -o helper.o || exit 1
    "$CINCEL" -c start.S -o start.o || exit 1
    "$CINCEL" main.c helper.o start.o -o prog || exit 1
    "$CINCEL" -shared helper.c -o libhelper.so || exit 1
) > "$work/run.log" 2>&1 || die "cincel failed with the wrappers: $(tail -3 "$work/run.log")"
[ "$("$prog/prog")" = 42 ] || die "the program built with the wrappers is wrong"

used=$(sort -u "$calls" | tr '\n' ' ')
echo "INDEPENDENCE tools=$used"
[ "$used" = "as ld " ] || die "cincel ran '$used', the README declares 'as ld'"
exit 0
