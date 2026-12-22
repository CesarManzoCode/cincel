# scripts/readme.py, scripts/ratios.py and scripts/results.py on synthetic
# inputs (vault/CONTRACT.md, sections 3, 6 and 8): the README regeneration
# touches only the marked block, is idempotent and does not depend on the
# order of the JSON keys; ratios.py prints both geometric means and exits 1
# when a threshold is not met; results.py writes cincel-suites/1 from raw
# outputs.
set -u
fail() { echo "measure_publish.sh: $*" >&2; exit 1; }
: "${TESTS_DIR:?TESTS_DIR must name the tests directory}"
scripts="$TESTS_DIR/../scripts"
for s in readme.py ratios.py results.py; do
    [ -f "$scripts/$s" ] || fail "scripts/$s is missing"
done

tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/results"

# measure.json: cincel runs at RUN s and compiles at COMP s; every other
# compiler takes 1 s for both.
measure() {
    python3 - "$1" "$2" "$3" <<'PY'
import json, sys
path, run, comp = sys.argv[1], float(sys.argv[2]), float(sys.argv[3])
programs = ["speedtest1", "lua", "zlib", "bzip2", "cincel"]
compilers = ["cincel", "gcc-O0", "gcc-O2", "clang-O0", "clang-O2", "tcc"]
def cell(c):
    r, k = (run, comp) if c == "cincel" else (1.0, 1.0)
    return {"compile_s": [k, k * 1.1, k * 0.9, k, k], "run_s": [r, r * 1.2, r * 0.8, r, r],
            "binary_bytes": 1000, "compiler_maxrss_kib": 2048, "binary": "build/measure/x/" + c}
data = {"schema": "cincel-measure/1",
        "machine": {"cpu": "Test CPU", "kernel": "1.0", "mem_kib": 1048576},
        "tools": {t: t + " 1.0" for t in ["cincel", "gcc", "clang", "tcc", "as", "ld", "glibc",
                                          "valgrind", "perf"]},
        "programs": programs, "compilers": compilers,
        "results": {p: {c: cell(c) for c in compilers} for p in programs},
        "instructions": {"status": 0, "speedtest1": {"cincel": 900, "gcc-O0": 1000}},
        "perf_cycles_u": {"status": 77, "reason": "perf is not installed"}}
with open(path, "w") as f:
    json.dump(data, f, indent=1)
PY
}

cat > "$tmp/results/suites.json" <<'JSON'
{"schema": "cincel-suites/1",
 "c_testsuite": {"total": 220, "pass": 216, "fail": 0, "skip": 4},
 "torture_execute": {"total": 1692, "pass": 1400, "fail": 70, "skip": 222},
 "torture_compile": {"total": 2003, "pass": 1700, "fail": 303, "crash": 0},
 "wacc": {"chapter": 20, "tests": 3000, "failures": 0},
 "invalid": {"total": 692, "ok": 692},
 "csmith": {"seeds": 5000, "mismatch": 0, "cincel_crash": 0, "timeouts": 3, "gcc_fail": 1},
 "yarpgen": {"seeds": 2000, "mismatch": 0, "cincel_crash": 0, "oversize": 5, "timeouts": 0, "gcc_fail": 0},
 "projects": {"sqlite": "PASS", "lua": "PASS", "zlib": "PASS", "bzip2": "PASS", "libpng": "PASS",
              "xz": "PASS", "pcre2": "PASS", "libyaml": "FAIL"},
 "bootstrap": {"fixpoint": true, "stage2_sha256": {"gcc": "aa", "clang": "aa", "tcc": "aa"}}}
JSON

# --- ratios.py
measure "$tmp/results/measure.json" 0.5 0.8
out=$(python3 "$scripts/ratios.py" "$tmp/results/measure.json") \
    || fail "ratios.py exited non-zero for ratios below 1: $out"
printf '%s\n' "$out" | grep -qx 'RUNTIME geomean=0.5000 threshold=1.00' || fail "bad RUNTIME line: $out"
printf '%s\n' "$out" | grep -qx 'COMPILE geomean=0.8000 threshold=1.00' || fail "bad COMPILE line: $out"

measure "$tmp/slow-run.json" 1.5 0.8
python3 "$scripts/ratios.py" "$tmp/slow-run.json" > "$tmp/out" 2>&1
[ $? -eq 1 ] || fail "ratios.py does not exit 1 when the runtime threshold fails"
grep -q '^RUNTIME geomean=1.5000 threshold=1.00$' "$tmp/out" || fail "slow run: bad RUNTIME line"

measure "$tmp/slow-compile.json" 0.5 1.2
python3 "$scripts/ratios.py" "$tmp/slow-compile.json" > "$tmp/out" 2>&1
[ $? -eq 1 ] || fail "ratios.py does not exit 1 when the compile threshold fails"

python3 "$scripts/ratios.py" "$tmp/does-not-exist.json" > /dev/null 2>&1
[ $? -eq 1 ] || fail "ratios.py does not exit 1 on a missing file"

# --- readme.py
cat > "$tmp/README.md" <<'MD'
# Título

Texto antes.

<!-- results:begin -->
viejo
<!-- results:end -->

Texto después.
MD
python3 "$scripts/readme.py" --results "$tmp/results" --readme "$tmp/README.md" \
    || fail "readme.py failed"
cp "$tmp/README.md" "$tmp/first.md"
python3 "$scripts/readme.py" --results "$tmp/results" --readme "$tmp/README.md" \
    || fail "readme.py failed the second time"
cmp -s "$tmp/first.md" "$tmp/README.md" || fail "the regeneration is not idempotent"

[ "$(head -n 5 "$tmp/README.md")" = "$(printf '# Título\n\nTexto antes.\n\n<!-- results:begin -->')" ] \
    || fail "readme.py changed the text before the block"
[ "$(tail -n 3 "$tmp/README.md")" = "$(printf '<!-- results:end -->\n\nTexto después.')" ] \
    || fail "readme.py changed the text after the block"
grep -q '^viejo$' "$tmp/README.md" && fail "the old block is still there"
for want in 'equivalente' 'comparable' 'cincel -O2' 'gcc -O0' '216 de 220 aprobadas' 'libyaml | falla' \
    'Test CPU' 'razón 0.900' 'no medido (estado 77: perf is not installed)' 'media geométrica'; do
    grep -qF "$want" "$tmp/README.md" || fail "the block lacks '$want'"
done

# Same data with the keys in another order: same text.
python3 - "$tmp/results" <<'PY'
import json, os, sys
def rev(o):
    if isinstance(o, dict):
        return {k: rev(o[k]) for k in reversed(list(o))}
    return [rev(x) for x in o] if isinstance(o, list) else o
for name in ("measure.json", "suites.json"):
    p = os.path.join(sys.argv[1], name)
    with open(p) as f:
        data = json.load(f)
    with open(p, "w") as f:
        json.dump(rev(data), f)
PY
python3 "$scripts/readme.py" --results "$tmp/results" --readme "$tmp/README.md" \
    || fail "readme.py failed on reordered keys"
cmp -s "$tmp/first.md" "$tmp/README.md" || fail "the text depends on the order of the JSON keys"

printf '# sin marcadores\n' > "$tmp/plain.md"
python3 "$scripts/readme.py" --results "$tmp/results" --readme "$tmp/plain.md" 2> /dev/null
[ $? -eq 1 ] || fail "readme.py does not exit 1 on a README without markers"

# --- results.py
v="$tmp/verify"
mkdir "$v"
printf 'total 220\npass 216\nfail 0\nskip 4\n' > "$v/c-testsuite.summary"
printf 'test\tstatus\treason\tflags\na.c\tpass\t\t\nb.c\tskip\tint128\t\nc.c\tfail\t\t\n' > "$v/torture-execute.tsv"
printf 'test\tstatus\treason\tflags\na.c\tpass\t\t\nb.c\tcrash\t\t\n' > "$v/torture-compile.tsv"
printf 'Ran 12 tests in 1.0s\n\nFAILED (failures=2, errors=1)\n' > "$v/wacc-20.log"
printf 'INVALID total=692 ok=692\n' > "$v/invalid.log"
printf '1\tok\t\n2\ttimeout\tx\n3\tmismatch\ty\n' > "$v/csmith.tsv"
printf 'seed\tstatus\tdetail\tmax_rss_kib\n1\toversize\t\t0\n2\tok\t\t10\n' > "$v/yarpgen.tsv"
printf 'paso\tstatus\nsqlite\t0\nlua\t1\nbootstrap\t0\n' > "$v/status.tsv"
printf 'PASS bzip2\nPASS libpng\nFAIL xz\nPASS pcre2\n' > "$v/projects.log"
printf 'BOOTSTRAP root=gcc fixpoint=ok\nBOOTSTRAP root=clang fixpoint=ok\nBOOTSTRAP root=tcc fixpoint=ok\n' > "$v/bootstrap.log"
d=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef
printf '%s  build/boot-gcc/s2/cincel\n%s  build/boot-clang/s2/cincel\n%s  build/boot-tcc/s2/cincel\n' \
    "$d" "$d" "$d" > "$v/bootstrap.sha256"
measure "$tmp/m.json" 0.5 0.5
python3 "$scripts/results.py" --verify "$v" --measure "$tmp/m.json" --out "$tmp/pub" \
    || fail "results.py failed on complete raw outputs"
cmp -s "$tmp/m.json" "$tmp/pub/measure.json" || fail "results/measure.json is not a copy"
python3 - "$tmp/pub/suites.json" "$d" <<'PY' || fail "results.py wrote wrong suites.json"
import json, sys
s = json.load(open(sys.argv[1]))
d = sys.argv[2]
expect = {
    "schema": "cincel-suites/1",
    "c_testsuite": {"total": 220, "pass": 216, "fail": 0, "skip": 4},
    "torture_execute": {"total": 3, "pass": 1, "fail": 1, "skip": 1},
    "torture_compile": {"total": 2, "pass": 1, "fail": 0, "crash": 1},
    "wacc": {"chapter": 20, "tests": 12, "failures": 3},
    "invalid": {"total": 692, "ok": 692},
    "csmith": {"seeds": 3, "mismatch": 1, "cincel_crash": 0, "timeouts": 1, "gcc_fail": 0},
    "yarpgen": {"seeds": 2, "mismatch": 0, "cincel_crash": 0, "oversize": 1, "timeouts": 0, "gcc_fail": 0},
    "projects": {"sqlite": "PASS", "lua": "FAIL", "zlib": "NOT RUN", "bzip2": "PASS", "libpng": "PASS",
                 "xz": "FAIL", "pcre2": "PASS", "libyaml": "NOT RUN"},
    "bootstrap": {"fixpoint": True, "stage2_sha256": {"gcc": d, "clang": d, "tcc": d}},
}
for k, v in expect.items():
    if s.get(k) != v:
        sys.exit("%s: got %r, want %r" % (k, s.get(k), v))
PY
rm "$v/invalid.log"
python3 "$scripts/results.py" --verify "$v" --measure "$tmp/m.json" --out "$tmp/pub2" > /dev/null 2>&1
[ $? -eq 1 ] || fail "results.py does not exit 1 when a raw output is missing"
[ -f "$tmp/pub2/suites.json" ] || fail "results.py did not write what it could"
exit 0
