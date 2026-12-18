# scripts/sqlite-tree.sh keeps the SQLite tree pristine around the suite:
# the test/probe.txt that test/shellB.test writes into the tree (and one
# left by an earlier run) is removed, and any other path added or removed,
# or a file changed, during the run fails the check.
set -u
fail() { echo "sqlite_tree.sh: $*" >&2; exit 1; }
tests=${TESTS_DIR:-$(cd "$(dirname "$0")/.." && pwd)}
root=$(cd "$tests/.." && pwd) || exit 1
tool="$root/scripts/sqlite-tree.sh"
[ -f "$tool" ] || fail "cannot find scripts/sqlite-tree.sh"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT

# A tree as extracted, a little older than the run.
fresh() {
    rm -rf "$tmp/src" "$tmp/list" "$tmp/stamp"
    mkdir -p "$tmp/src/test" "$tmp/src/src" || exit 1
    echo 'set x 1' > "$tmp/src/test/a.test"
    echo 'int x;' > "$tmp/src/src/main.c"
    touch -d '2000-01-01 00:00:00' "$tmp/src/test/a.test" "$tmp/src/src/main.c"
}
snapshot() {
    sh "$tool" snapshot "$tmp/src" "$tmp/list" || fail "snapshot failed: $1"
    : > "$tmp/stamp"
}
check() {
    sh "$tool" check "$tmp/src" "$tmp/list" "$tmp/stamp" 2> "$tmp/err"
}

# Untouched: passes.
fresh
snapshot untouched
check || fail "an untouched tree fails: $(cat "$tmp/err")"

# The suite's probe.txt: removed, and the tree passes.
fresh
snapshot probe
printf xyzzy > "$tmp/src/test/probe.txt"
check || fail "a tree with only test/probe.txt fails: $(cat "$tmp/err")"
[ ! -e "$tmp/src/test/probe.txt" ] || fail "test/probe.txt was not removed"

# A probe.txt left by an earlier run: gone after the snapshot.
fresh
printf xyzzy > "$tmp/src/test/probe.txt"
snapshot leftover
[ ! -e "$tmp/src/test/probe.txt" ] || fail "snapshot kept a leftover test/probe.txt"
grep -q 'probe.txt' "$tmp/list" && fail "the snapshot lists test/probe.txt"
check || fail "a tree with a removed leftover fails: $(cat "$tmp/err")"

# Another new file fails.
fresh
snapshot added
echo new > "$tmp/src/test/other.txt"
check && fail "a new test/other.txt passes"
grep -q 'other.txt' "$tmp/err" || fail "the message does not name test/other.txt: $(cat "$tmp/err")"

# A new directory fails.
fresh
snapshot newdir
mkdir "$tmp/src/test/testdir1"
check && fail "a new directory passes"

# A removed file fails.
fresh
snapshot removed
rm "$tmp/src/src/main.c"
check && fail "a removed src/main.c passes"
grep -q 'main.c' "$tmp/err" || fail "the message does not name src/main.c: $(cat "$tmp/err")"

# A changed file fails.
fresh
snapshot changed
sleep 1
echo 'int y;' >> "$tmp/src/src/main.c"
check && fail "a changed src/main.c passes"
grep -q 'main.c' "$tmp/err" || fail "the message does not name src/main.c: $(cat "$tmp/err")"

exit 0
