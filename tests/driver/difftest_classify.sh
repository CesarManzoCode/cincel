# Classification of scripts/csmith.py and scripts/yarpgen.py (vault/CONTRACT.md,
# sections 6 and 7) with fake generators and compilers. The fake programs
# carry their seed in a comment, and the fake compilers act on it:
#   1 ok; 2 cincel exits 1; 3 cincel dies by SIGSEGV; 4 the cincel binary
#   prints something else; 5 the cincel binary runs too long; 6 cincel
#   compiles too long; 7 the cincel binary dies by SIGABRT; 8 gcc fails;
#   9 (YARPGen only) the generated code is larger than 256 KiB.
set -u
fail() { echo "difftest_classify.sh: $*" >&2; exit 1; }
: "${TESTS_DIR:?TESTS_DIR must name the tests directory}"
scripts="$TESTS_DIR/../scripts"
[ -f "$scripts/csmith.py" ] || fail "scripts/csmith.py is missing"
[ -f "$scripts/yarpgen.py" ] || fail "scripts/yarpgen.py is missing"

tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
bin="$tmp/bin"
mkdir "$bin"

cat > "$bin/fake-csmith" <<'SH'
#!/bin/sh
seed= out=
while [ $# -gt 0 ]; do
    case $1 in
    --seed) seed=$2; shift ;;
    -o) out=$2; shift ;;
    esac
    shift
done
printf '/* SEED=%s */\nint main(void) { return 0; }\n' "$seed" > "$out"
SH

cat > "$bin/fake-yarpgen" <<'SH'
#!/bin/sh
seed= dir=
while [ $# -gt 0 ]; do
    case $1 in
    --seed=*) seed=${1#--seed=} ;;
    -o) dir=$2; shift ;;
    esac
    shift
done
echo 'extern int x;' > "$dir/init.h"
printf '/* SEED=%s */\n#include "init.h"\nint main(void) { return 0; }\n' "$seed" > "$dir/driver.c"
echo 'int x;' > "$dir/func.c"
if [ "$seed" = 9 ]; then
    head -c 300000 /dev/zero | tr '\0' '/' >> "$dir/func.c"
fi
SH

# Shared part of the fake compilers: finds -o and the seed of the sources,
# and writes a binary that prints "checksum = <seed>".
cat > "$bin/fake-common" <<'SH'
out= srcs=
while [ $# -gt 0 ]; do
    case $1 in
    -o) out=$2; shift ;;
    *.c) srcs="$srcs $1" ;;
    esac
    shift
done
seed=$(cat $srcs | sed -n 's/.*SEED=\([0-9]*\).*/\1/p' | head -n 1)
binary() {
    printf '#!/bin/sh\n%s\n' "$1" > "$out"
    chmod +x "$out"
}
SH

cat > "$bin/fake-gcc" <<SH
#!/bin/sh
. "$bin/fake-common"
SH
cat >> "$bin/fake-gcc" <<'SH'
if [ "$seed" = 8 ]; then
    echo "fake-gcc: error" >&2
    exit 1
fi
binary "echo checksum = $seed"
SH

cat > "$bin/fake-cincel" <<SH
#!/bin/sh
. "$bin/fake-common"
SH
cat >> "$bin/fake-cincel" <<'SH'
case $seed in
2) echo "fake-cincel: error: rejected" >&2; exit 1 ;;
3) kill -SEGV $$ ;;
4) binary "echo checksum = other" ;;
5) binary "exec sleep 30" ;;
6) exec sleep 30 ;;
7) binary 'kill -ABRT $$' ;;
*) binary "echo checksum = $seed" ;;
esac
SH
chmod +x "$bin"/fake-*

opts="--gcc $bin/fake-gcc --compile-timeout 3 --run-timeout 2 --jobs 9"
export CINCEL="$bin/fake-cincel"

# expect_status TSV SEED STATUS
expect_status() {
    got=$(awk -F '\t' -v s="$2" '$1 == s { print $2 }' "$1")
    [ "$got" = "$3" ] || fail "$(basename "$1"): seed $2 is '$got', expected '$3'"
}

# ---- Csmith
out="$tmp/csmith"
python3 "$scripts/csmith.py" --seeds 1-8 --out "$out" --generator "$bin/fake-csmith" \
    --runtime "$tmp" $opts > "$tmp/csmith.stdout" 2> "$tmp/csmith.stderr"
rc=$?
[ $rc -eq 1 ] || fail "csmith.py exited $rc, expected 1: $(cat "$tmp/csmith.stderr")"
line=$(grep '^CSMITH ' "$tmp/csmith.stdout")
[ "$line" = "CSMITH seeds=8 mismatch=2 cincel_crash=3 timeouts=1 gcc_fail=1" ] ||
    fail "csmith summary is '$line'"
tsv="$out/csmith.tsv"
[ "$(head -n 1 "$tsv")" = "$(printf 'seed\tstatus\tdetail')" ] || fail "csmith.tsv header"
[ "$(sed 1d "$tsv" | wc -l)" -eq 8 ] || fail "csmith.tsv does not have 8 rows"
for pair in 1:ok 2:cincel_crash 3:cincel_crash 4:mismatch 5:timeout 6:cincel_crash \
            7:mismatch 8:gcc_fail; do
    expect_status "$tsv" "${pair%%:*}" "${pair#*:}"
done
for seed in 4 7; do
    for f in p.c gcc.out cincel.out; do
        [ -f "$out/csmith-failures/$seed/$f" ] || fail "csmith seed $seed: $f not saved"
    done
done
grep -q 'SEED=4' "$out/csmith-failures/4/p.c" || fail "csmith seed 4: wrong program saved"
grep -q 'checksum = other' "$out/csmith-failures/4/cincel.out" || fail "csmith seed 4: cincel output"
grep -q 'checksum = 4' "$out/csmith-failures/4/gcc.out" || fail "csmith seed 4: gcc output"
[ ! -d "$out/csmith-failures/1" ] || fail "csmith seed 1 saved as a discrepancy"

python3 "$scripts/csmith.py" --seeds 1 --out "$tmp/csmith-ok" --generator "$bin/fake-csmith" \
    --runtime "$tmp" $opts > "$tmp/ok.stdout" 2>&1 || fail "csmith.py on seed 1 did not exit 0"
grep -qx 'CSMITH seeds=1 mismatch=0 cincel_crash=0 timeouts=0 gcc_fail=0' "$tmp/ok.stdout" ||
    fail "csmith summary for seed 1: $(cat "$tmp/ok.stdout")"

# ---- YARPGen
out="$tmp/yarpgen"
python3 "$scripts/yarpgen.py" --seeds 1-9 --out "$out" --generator "$bin/fake-yarpgen" \
    $opts > "$tmp/yarpgen.stdout" 2> "$tmp/yarpgen.stderr"
rc=$?
[ $rc -eq 1 ] || fail "yarpgen.py exited $rc, expected 1: $(cat "$tmp/yarpgen.stderr")"
line=$(grep '^YARPGEN ' "$tmp/yarpgen.stdout")
case $line in
"YARPGEN seeds=9 mismatch=2 cincel_crash=3 oversize=1 timeouts=1 gcc_fail=1 max_rss_mib="[0-9]*) ;;
*) fail "yarpgen summary is '$line'" ;;
esac
case ${line##*max_rss_mib=} in
*[!0-9]*) fail "yarpgen max_rss_mib is not a number: '$line'" ;;
esac
tsv="$out/yarpgen.tsv"
[ "$(head -n 1 "$tsv")" = "$(printf 'seed\tstatus\tdetail\tmax_rss_kib')" ] || fail "yarpgen.tsv header"
[ "$(sed 1d "$tsv" | wc -l)" -eq 9 ] || fail "yarpgen.tsv does not have 9 rows"
for pair in 1:ok 2:cincel_crash 3:cincel_crash 4:mismatch 5:timeout 6:cincel_crash \
            7:mismatch 8:gcc_fail 9:oversize; do
    expect_status "$tsv" "${pair%%:*}" "${pair#*:}"
done
sed 1d "$tsv" | awk -F '\t' 'NF != 4 || $4 !~ /^[0-9]+$/ { bad = 1 } END { exit bad }' ||
    fail "yarpgen.tsv has a row without a numeric max_rss_kib"
for f in init.h driver.c func.c gcc.out cincel.out; do
    [ -f "$out/yarpgen-failures/4/$f" ] || fail "yarpgen seed 4: $f not saved"
done
[ ! -d "$out/yarpgen-failures/9" ] || fail "yarpgen oversize seed saved as a discrepancy"

python3 "$scripts/yarpgen.py" --seeds 1 --out "$tmp/yarpgen-ok" --generator "$bin/fake-yarpgen" \
    $opts > "$tmp/ok.stdout" 2>&1 || fail "yarpgen.py on seed 1 did not exit 0"
grep -q '^YARPGEN seeds=1 mismatch=0 cincel_crash=0 oversize=0 timeouts=0 gcc_fail=0 max_rss_mib=[0-9]*$' \
    "$tmp/ok.stdout" || fail "yarpgen summary for seed 1: $(cat "$tmp/ok.stdout")"
exit 0
