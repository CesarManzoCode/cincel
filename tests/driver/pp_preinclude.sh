# -include files are read, in order, before the main file and are looked
# up from the current directory; a missing one is an error.
set -u
. "$(dirname "$0")/pp/lib.sh"
cd "$pp_dir" || exit 1
"$CINCEL" -E -include pre1.h -include pre2.h preinc.c > "$tmp/o.i" 2> "$tmp/err" ||
    fail "cincel failed: $(cat "$tmp/err")"
squash "$tmp/o.i" > "$tmp/got"
squash preinc.expected > "$tmp/want"
cmp -s "$tmp/got" "$tmp/want" || fail "wrong tokens: $(text_lines "$tmp/o.i")"

"$CINCEL" -E -include cincel_missing_header.h preinc.c > "$tmp/o.i" 2> "$tmp/err"
code=$?
[ "$code" -eq 1 ] || fail "a missing -include exited with $code, expected 1"
grep -q 'cincel_missing_header.h' "$tmp/err" || fail "the error does not name the file"
exit 0
