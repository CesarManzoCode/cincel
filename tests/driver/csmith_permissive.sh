# scripts/csmith.py compiles with `$CINCEL -O1 -w -fpermissive` and with
# `gcc -O0 -w`, without -fpermissive (vault/CONTRACT.md, section 7 and D29).
# The fake cincel rejects the program unless it gets -fpermissive; the fake
# gcc rejects it if it gets that option.
set -u
fail() { echo "csmith_permissive.sh: $*" >&2; exit 1; }
: "${TESTS_DIR:?TESTS_DIR must name the tests directory}"
scripts="$TESTS_DIR/../scripts"
[ -f "$scripts/csmith.py" ] || fail "scripts/csmith.py is missing"

tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
bin="$tmp/bin"
mkdir "$bin"

cat > "$bin/fake-csmith" <<'SH'
#!/bin/sh
out=
while [ $# -gt 0 ]; do
    case $1 in
    -o) out=$2; shift ;;
    esac
    shift
done
echo 'int main(void) { return 0; }' > "$out"
SH

# fake-compiler NAME WANT: WANT=1 requires -fpermissive, WANT=0 forbids it.
for pair in cincel:1 gcc:0; do
    name=${pair%%:*} want=${pair#*:}
    cat > "$bin/fake-$name" <<SH
#!/bin/sh
want=$want
SH
    cat >> "$bin/fake-$name" <<'SH'
out= got=0
while [ $# -gt 0 ]; do
    case $1 in
    -o) out=$2; shift ;;
    -fpermissive) got=1 ;;
    esac
    shift
done
if [ "$got" != "$want" ]; then
    echo "fake compiler: -fpermissive given=$got, wanted=$want" >&2
    exit 1
fi
printf '#!/bin/sh\necho checksum = 0\n' > "$out"
chmod +x "$out"
SH
done
chmod +x "$bin"/fake-*

CINCEL="$bin/fake-cincel" python3 "$scripts/csmith.py" --seeds 1-2 --out "$tmp/out" \
    --generator "$bin/fake-csmith" --runtime "$tmp" --gcc "$bin/fake-gcc" \
    --compile-timeout 5 --run-timeout 5 > "$tmp/stdout" 2> "$tmp/stderr" ||
    fail "csmith.py failed: $(cat "$tmp/stdout" "$tmp/stderr" "$tmp/out/csmith.tsv" 2>/dev/null)"
grep -qx 'CSMITH seeds=2 mismatch=0 cincel_crash=0 timeouts=0 gcc_fail=0' "$tmp/stdout" ||
    fail "summary: $(cat "$tmp/stdout")"
exit 0
