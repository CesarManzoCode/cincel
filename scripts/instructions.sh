#!/bin/sh
# Instruction counts of speedtest1 (vault/CONTRACT.md, sections 6, 7 and 8;
# decision D12).
#
#   sh scripts/instructions.sh [build/measure/measure.json]
#
# Runs cachegrind (`valgrind --tool=cachegrind --cache-sim=no`) on the
# speedtest1 binaries of cincel and of gcc -O0 that scripts/measure.py
# built, with `--size 25 --memdb`, and writes into the JSON the block
#   "instructions": {"status": 0, "speedtest1": {"cincel": N, "gcc-O0": N}}
# (status 77 with `reason` if valgrind is missing). Prints
#   INSTRUCTIONS cincel=<n> gcc_O0=<n> ratio=<x>
# The cachegrind output goes to build/verify/instructions/.
# Exit: 0 if Ir(cincel) / Ir(gcc -O0) <= 1.00, 1 if not (or if a run
# fails), 77 if valgrind is missing.
set -u
HARNESS=instructions.sh
OWN_CINCEL=1
. "$(dirname -- "$0")/lib.sh"

json=${1:-$ROOT/build/measure/measure.json}
block() { python3 "$ROOT/scripts/jsonblock.py" "$json" instructions "$1"; }

[ -f "$json" ] || die "$json is missing (run scripts/measure.py first)"
if ! command -v valgrind > /dev/null 2>&1; then
    block '{"status": 77, "reason": "valgrind is not installed"}'
    echo "$HARNESS: missing tool: valgrind" >&2
    exit 77
fi

out="$VERIFY/instructions"
rm -rf "$out" && mkdir -p "$out" || exit 1

# ir COMPILER: prints the I refs of that speedtest1 binary.
ir() {
    bin=$(python3 "$ROOT/scripts/jsonblock.py" "$json" --binary speedtest1 "$1") || return 1
    [ -x "$bin" ] || { echo "$HARNESS: $bin is not an executable" >&2; return 1; }
    (cd "$out" && valgrind --tool=cachegrind --cache-sim=no \
        --cachegrind-out-file="$out/cachegrind.$1.out" "$bin" --size 25 --memdb \
        > "$out/$1.stdout" 2> "$out/$1.stderr") || {
        echo "$HARNESS: cachegrind on $bin failed" >&2
        return 1
    }
    sed -n 's/.*I[[:space:]]*refs:[[:space:]]*\([0-9,]*\).*/\1/p' "$out/$1.stderr" | tail -n 1 | tr -d ,
}

mine=$(ir cincel) && [ -n "$mine" ] || die "no instruction count for cincel"
base=$(ir gcc-O0) && [ -n "$base" ] || die "no instruction count for gcc -O0"
block "{\"status\": 0, \"speedtest1\": {\"cincel\": $mine, \"gcc-O0\": $base}}" || exit 1
ratio=$(awk -v a="$mine" -v b="$base" 'BEGIN { printf "%.4f", a / b }')
echo "INSTRUCTIONS cincel=$mine gcc_O0=$base ratio=$ratio"
awk -v a="$mine" -v b="$base" 'BEGIN { exit !(a / b <= 1.00) }' \
    || die "Ir(cincel) / Ir(gcc -O0) = $ratio > 1.00"
exit 0
