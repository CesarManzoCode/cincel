#!/bin/sh
# writing-a-c-compiler-tests (vault/CONTRACT.md, sections 6 and 7).
#   scripts/wacc.sh N [options]
# Copies the pristine suite to build/wacc (test_compiler deletes what it
# generates inside the tree), runs
# `./test_compiler <path of cincel-wacc> --chapter N [options]` there and
# keeps its output in build/verify/wacc-N.log. Passes if test_compiler
# reports no failures.
# Exit: 0 pass, 1 fail, 77 missing system tool.
set -u
HARNESS=wacc.sh
. "$(dirname -- "$0")/lib.sh"
need as ld python3 gcc

[ $# -ge 1 ] || { echo "usage: scripts/wacc.sh N [options]" >&2; exit 2; }
chapter=$1
shift
case $chapter in
''|*[!0-9]*) echo "wacc.sh: chapter must be a number, got '$chapter'" >&2; exit 2 ;;
esac

PRISTINE="$ROOT/.cache/src/writing-a-c-compiler-tests"
[ -x "$PRISTINE/test_compiler" ] || die "$PRISTINE is missing (run make fetch)"

work="$ROOT/build/wacc"
rm -rf "$work" && mkdir -p "$ROOT/build" || exit 1
cp -R "$PRISTINE" "$work" || exit 1

log="$VERIFY/wacc-$chapter.log"
: > "$log" || exit 1
cd "$work" || exit 1
./test_compiler "$ROOT/scripts/wacc/cincel-wacc" --chapter "$chapter" "$@" >> "$log" 2>&1
status=$?
result=$(grep -E '^(OK|FAILED)' "$log" | tail -n 1)
ran=$(grep -E '^Ran [0-9]+ test' "$log" | tail -n 1)
echo "WACC chapter=$chapter status=$status ${ran:-} ${result:-}"
[ "$status" -eq 0 ] || die "test_compiler exited with $status (see $log)"
exit 0
