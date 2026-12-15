# The c-testsuite runner and skip list (vault/CONTRACT.md, sections 6 and 7):
# cincel.skip is a sh script that prints only ./tests/single-exec/NNNNN.c
# paths, one per echo, each echo with "# motivo: <text>" on its line, no
# path twice; the runner compiles with $CINCEL -std=c11 -O1 and links with
# -lm, both are executable, and c-testsuite.sh requires 213 of 220.
set -u
fail() { echo "ctestsuite_skip.sh: $*" >&2; exit 1; }
: "${TESTS_DIR:?TESTS_DIR must name the tests directory}"
dir="$TESTS_DIR/../scripts/c-testsuite"
skip="$dir/cincel.skip"
runner="$dir/cincel"
[ -x "$skip" ] || fail "cincel.skip is not executable"
[ -x "$runner" ] || fail "the runner is not executable"
head -n 1 "$skip" | grep -q '^#! */bin/sh' || fail "cincel.skip is not a sh script"
grep -q '"$CINCEL" -std=c11 -O1 ' "$runner" || fail "the runner does not compile with \$CINCEL -std=c11 -O1"
grep -q '"$CINCEL" -std=c11 -O1 .* -lm$' "$runner" || fail "the runner does not link with -lm"
harness="$TESTS_DIR/../scripts/c-testsuite.sh"
grep -q '^TOTAL=220$' "$harness" || fail "c-testsuite.sh does not count 220 tests"
grep -q '^MIN_PASS=213$' "$harness" || fail "c-testsuite.sh does not require 213 passed"

tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
(cd "$tmp" && sh "$skip") > "$tmp/out" || fail "cincel.skip exited with $?"

# Every printed line is a test path, and none repeats.
bad=$(grep -v -E '^\./tests/single-exec/[0-9]{5}\.c$' "$tmp/out")
[ -z "$bad" ] || fail "lines that are not test paths: $bad"
[ "$(sort "$tmp/out" | uniq -d)" = "" ] || fail "a test is listed twice"

# Every line that echoes a path carries its reason, and nothing else prints.
grep -E '^[[:space:]]*echo' "$skip" > "$tmp/echoes"
while IFS= read -r line; do
    printf '%s\n' "$line" | grep -q -E '^[[:space:]]*echo[[:space:]]+\./tests/single-exec/[0-9]{5}\.c[[:space:]]+# motivo: [^[:space:]]' \
        || fail "echo without '# motivo: <text>': $line"
done < "$tmp/echoes"
[ "$(wc -l < "$tmp/echoes")" -eq "$(wc -l < "$tmp/out")" ] || fail "printed lines and echoes differ"
grep -v -E '^[[:space:]]*(#|echo[[:space:]]|$)' "$skip" | grep -q . \
    && fail "cincel.skip has commands other than echo"
exit 0
