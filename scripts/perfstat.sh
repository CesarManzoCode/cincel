#!/bin/sh
# Cycles of speedtest1 in user space (vault/CONTRACT.md, sections 6 and 8;
# decision D12).
#
#   sh scripts/perfstat.sh [build/measure/measure.json]
#
# Runs `perf stat -x, -e cycles:u` on the speedtest1 binaries of cincel and
# of gcc -O0 that scripts/measure.py built (`--size 25 --memdb`, under
# `taskset -c 2`) and writes into the JSON the block
#   "perf_cycles_u": {"status": 0, "speedtest1": {"cincel": N, "gcc-O0": N}}
# or, if perf is missing or has no permission to count, status 77 with
# `reason` and no figures. Prints `PERFSTAT cincel=<n> gcc_O0=<n>`. The raw
# perf output goes to build/verify/perfstat/.
# Exit: 0 counted, 1 a run failed, 77 perf missing or without permission.
set -u
HARNESS=perfstat.sh
OWN_CINCEL=1
. "$(dirname -- "$0")/lib.sh"

json=${1:-$ROOT/build/measure/measure.json}
block() { python3 "$ROOT/scripts/jsonblock.py" "$json" perf_cycles_u "$1"; }
unavailable() {
    block "{\"status\": 77, \"reason\": \"$1\"}"
    echo "$HARNESS: $1" >&2
    exit 77
}

[ -f "$json" ] || die "$json is missing (run scripts/measure.py first)"
command -v perf > /dev/null 2>&1 || unavailable "perf is not installed"
need taskset

out="$VERIFY/perfstat"
rm -rf "$out" && mkdir -p "$out" || exit 1

# A trivial command tells a missing permission from a failing binary.
perf stat -x, -e cycles:u -o "$out/probe.csv" true > /dev/null 2>&1 \
    || unavailable "perf stat cannot count cycles:u (permission or kernel support)"
if grep -q -e '<not supported>' -e '<not counted>' "$out/probe.csv"; then
    unavailable "perf stat reports cycles:u as not supported or not counted"
fi

# cycles COMPILER: prints the cycles:u of that speedtest1 binary.
cycles() {
    bin=$(python3 "$ROOT/scripts/jsonblock.py" "$json" --binary speedtest1 "$1") || return 1
    [ -x "$bin" ] || { echo "$HARNESS: $bin is not an executable" >&2; return 1; }
    (cd "$out" && perf stat -x, -e cycles:u -o "$out/$1.csv" \
        taskset -c 2 "$bin" --size 25 --memdb > "$out/$1.stdout" 2> "$out/$1.stderr") || {
        echo "$HARNESS: perf stat on $bin failed" >&2
        return 1
    }
    awk -F, '$3 ~ /^cycles(:u)?$/ && $1 ~ /^[0-9]+$/ { n = $1 } END { if (n != "") print n }' "$out/$1.csv"
}

mine=$(cycles cincel) && [ -n "$mine" ] || die "no cycle count for cincel"
base=$(cycles gcc-O0) && [ -n "$base" ] || die "no cycle count for gcc -O0"
block "{\"status\": 0, \"speedtest1\": {\"cincel\": $mine, \"gcc-O0\": $base}}" || exit 1
echo "PERFSTAT cincel=$mine gcc_O0=$base"
exit 0
