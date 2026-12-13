#!/bin/sh
# c-testsuite (vault/CONTRACT.md, sections 6 and 7). Copies the pristine
# tree to build/c-testsuite, installs scripts/c-testsuite/cincel and
# cincel.skip in runners/single-exec/, runs
# `./single-exec cincel | ./scripts/tapsummary` and keeps
# build/verify/c-testsuite.tap and build/verify/c-testsuite.summary.
# Passes with at least 215 of the 220 tests passed.
# Exit: 0 pass, 1 fail, 77 missing system tool.
set -u
HARNESS=c-testsuite.sh
. "$(dirname -- "$0")/lib.sh"
need as ld python3 timeout diff uname
python3 -c 'import sqlite3' 2> /dev/null || {
    echo "$HARNESS: python3 has no sqlite3 module (the suite's skip set needs it)" >&2
    exit 77
}

PRISTINE="$ROOT/.cache/src/c-testsuite"
TOTAL=220
MIN_PASS=215
[ -x "$PRISTINE/single-exec" ] || die "$PRISTINE is missing (run make fetch)"

work="$ROOT/build/c-testsuite"
rm -rf "$work" && mkdir -p "$ROOT/build" || exit 1
cp -R "$PRISTINE" "$work" || exit 1
cp "$ROOT/scripts/c-testsuite/cincel" "$ROOT/scripts/c-testsuite/cincel.skip" \
    "$work/runners/single-exec/" || exit 1
chmod +x "$work/runners/single-exec/cincel" "$work/runners/single-exec/cincel.skip" || exit 1

tap="$VERIFY/c-testsuite.tap"
summary="$VERIFY/c-testsuite.summary"
cd "$work" || exit 1
./single-exec cincel | tee "$tap" | ./scripts/tapsummary > "$summary"
status=$?
cat "$summary"
[ "$status" -eq 0 ] || die "tapsummary exited with $status"

total=$(sed -n 's/^total \([0-9][0-9]*\)$/\1/p' "$summary")
pass=$(sed -n 's/^pass \([0-9][0-9]*\)$/\1/p' "$summary")
fail=$(sed -n 's/^fail \([0-9][0-9]*\)$/\1/p' "$summary")
skip=$(sed -n 's/^skip \([0-9][0-9]*\)$/\1/p' "$summary")
[ -n "$total" ] && [ -n "$pass" ] && [ -n "$fail" ] && [ -n "$skip" ] \
    || die "cannot read the summary"
echo "C-TESTSUITE total=$total pass=$pass fail=$fail skip=$skip"
[ "$total" -eq "$TOTAL" ] || die "expected $TOTAL tests, the suite has $total"
[ "$pass" -ge "$MIN_PASS" ] || die "$pass passed, at least $MIN_PASS required"
exit 0
