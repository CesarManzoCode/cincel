# An object compiled by cincel carries `cincel 1.0.0` in its .comment
# section, from the `.ident "cincel 1.0.0"` directive of the assembly.
set -u
fail() { echo "ident_comment.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1

printf 'int answer(void) { return 42; }\n' > t.c
"$CINCEL" -S t.c -o t.s || fail "-S exited with $?"
grep -q '^[[:space:]]*\.ident[[:space:]]*"cincel 1\.0\.0"$' t.s \
    || fail "assembly lacks .ident \"cincel 1.0.0\""

"$CINCEL" -c t.c -o t.o || fail "-c exited with $?"
objcopy --dump-section .comment=comment.bin t.o t.copy.o \
    || fail "objcopy cannot extract .comment"
[ -s comment.bin ] || fail ".comment section is missing or empty"
tr '\000' '\n' < comment.bin | grep -qx 'cincel 1.0.0' \
    || fail ".comment does not hold 'cincel 1.0.0'"
exit 0
