#!/bin/sh
# Stage equivalence (vault/CONTRACT.md, section 6). Builds stage 1
# (make CC=gcc BUILDDIR=build/boot-gcc/s1) and stage 2 (make CC=<stage 1>
# BUILDDIR=build/boot-gcc/s2) from scratch, as scripts/bootstrap.sh does,
# runs c-testsuite (scripts/c-testsuite.sh) and torture execute
# (scripts/torture.py execute) with each, and requires an empty diff between
# the reports of the two stages:
#   - c-testsuite: the TAP result lines (`ok N ...`, `not ok N ...`); the
#     rest of the TAP is the runner's trace, which names the binary;
#   - torture execute: the whole torture-execute.tsv.
# The reports and diffs go to build/verify/stage-equiv/. The c-testsuite.*
# and torture-execute.tsv that make verify left in build/verify/ are put
# back afterwards. Whether each suite meets its own threshold is not this
# harness's criterion (that is c-testsuite.sh's and torture.py's); only the
# equality of the two stages is.
# Exit: 0 pass, 1 fail, 77 missing system tool.
set -u
HARNESS=stage-equiv.sh
OWN_CINCEL=1
. "$(dirname -- "$0")/lib.sh"
need gcc make as ld diff python3

# Under make verify, the variables of the outer make (CC, BUILDDIR,
# EXTRA_CFLAGS) must not reach the stage builds.
unset MAKEFLAGS MFLAGS MAKELEVEL EXTRA_CFLAGS EXTRA_LDFLAGS
jobs=$(nproc 2> /dev/null || echo 1)
out="$VERIFY/stage-equiv"
rm -rf "$out" && mkdir -p "$out/saved" || exit 1
cd "$ROOT" || exit 1

for f in c-testsuite.tap c-testsuite.summary torture-execute.tsv; do
    [ -f "$VERIFY/$f" ] && cp "$VERIFY/$f" "$out/saved/"
done
restore() {
    for f in c-testsuite.tap c-testsuite.summary torture-execute.tsv; do
        rm -f "$VERIFY/$f"
        [ -f "$out/saved/$f" ] && cp "$out/saved/$f" "$VERIFY/$f"
    done
}

# build N CC: builds build/boot-gcc/sN/cincel with CC from scratch.
build() {
    dir="build/boot-gcc/s$1"
    rm -rf "$dir"
    make -j"$jobs" CC="$2" BUILDDIR="$dir" > "$out/build-s$1.log" 2>&1 \
        || die "stage $1 failed (see build/verify/stage-equiv/build-s$1.log)"
}
build 1 gcc
build 2 "$ROOT/build/boot-gcc/s1/cincel"

# run N: both suites with stage N; reports in $out/sN/.
run() {
    mkdir -p "$out/s$1" || exit 1
    rm -f "$VERIFY/c-testsuite.tap" "$VERIFY/torture-execute.tsv"
    CINCEL="$ROOT/build/boot-gcc/s$1/cincel" sh scripts/c-testsuite.sh > "$out/s$1/c-testsuite.log" 2>&1
    status=$?
    [ "$status" -eq 77 ] && { restore; echo "$HARNESS: c-testsuite.sh exited 77" >&2; exit 77; }
    [ -f "$VERIFY/c-testsuite.tap" ] || { restore; die "c-testsuite with stage $1 left no TAP (exit $status)"; }
    grep -E '^(not )?ok ' "$VERIFY/c-testsuite.tap" > "$out/s$1/c-testsuite.results"
    [ -s "$out/s$1/c-testsuite.results" ] || { restore; die "c-testsuite with stage $1 has no results"; }

    CINCEL="$ROOT/build/boot-gcc/s$1/cincel" python3 scripts/torture.py execute > "$out/s$1/torture-execute.log" 2>&1
    status=$?
    [ -f "$VERIFY/torture-execute.tsv" ] || { restore; die "torture execute with stage $1 left no TSV (exit $status)"; }
    cp "$VERIFY/torture-execute.tsv" "$out/s$1/torture-execute.tsv" || exit 1
    echo "stage $1: $(grep -c '^ok ' "$out/s$1/c-testsuite.results") c-testsuite ok," \
        "$(grep -c '	pass	' "$out/s$1/torture-execute.tsv") torture execute pass"
}
run 1
run 2
restore

ok=1
diff "$out/s1/c-testsuite.results" "$out/s2/c-testsuite.results" > "$out/c-testsuite.diff" || ok=0
diff "$out/s1/torture-execute.tsv" "$out/s2/torture-execute.tsv" > "$out/torture-execute.diff" || ok=0
cts=$(grep -c '^[<>]' "$out/c-testsuite.diff")
tor=$(grep -c '^[<>]' "$out/torture-execute.diff")
echo "STAGE-EQUIV c-testsuite_diff_lines=$cts torture_execute_diff_lines=$tor"
[ "$ok" -eq 1 ] || {
    head -20 "$out/c-testsuite.diff" "$out/torture-execute.diff" >&2
    die "the reports of stage 1 and stage 2 differ"
}
exit 0
