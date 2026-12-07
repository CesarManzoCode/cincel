# Include search order of vault/CONTRACT.md, section 2.3: "..." first in the
# includer's directory and -iquote; then -I, embedded headers, -isystem,
# system directories and -idirafter; -nostdinc and #include_next.
set -u
. "$(dirname "$0")/pp/lib.sh"
cd "$pp_dir/inc" || exit 1

expect() {
    want=$1
    shift
    run_E "$tmp/o.i" "$@"
    squash "$tmp/o.i" > "$tmp/got"
    printf '%s' "$want" > "$tmp/want"
    cmp -s "$tmp/got" "$tmp/want" || fail "$*: expected $want, got $(cat "$tmp/got")"
}

expect from_a -Ia -Ib main_angle.c
expect from_b -Ib -Ia main_angle.c
expect from_b -isystem a -Ib main_angle.c
expect from_b -idirafter a -Ib main_angle.c
expect from_a -idirafter a main_angle.c
expect from_q -iquote q -Ia main_quote.c
expect from_a -iquote q -Ia main_angle.c
expect from_inc -Ia main_cur.c
expect from_a_h3from_b_h3 -Ia -Ib main_next.c

# The embedded <stddef.h> comes after -I and before the system directories.
run_E "$tmp/o.i" main_stddef.c
grep -Fq '"<cincel>/stddef.h"' "$tmp/o.i" || fail "the embedded stddef.h was not used"
run_E "$tmp/o.i" -Isys main_stddef.c
grep -q 'user_stddef' "$tmp/o.i" || fail "-I did not come before the embedded stddef.h"

for f in main_stddef.c main_stdio.c; do
    "$CINCEL" -E -nostdinc "$f" > "$tmp/o.i" 2> "$tmp/err"
    code=$?
    [ "$code" -eq 1 ] || fail "-nostdinc $f exited with $code, expected 1"
    grep -q 'No such file or directory' "$tmp/err" || fail "-nostdinc $f: $(cat "$tmp/err")"
done
exit 0
