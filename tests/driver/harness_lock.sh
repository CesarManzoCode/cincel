# One run of each harness at a time (scripts/lib.sh and
# scripts/harnesslock.py): while a harness runs, build/locks/<name>.lock is
# held, so a second run of the same harness waits; a harness of another name
# does not; and the lock is released when the harness exits. Run on copies
# of the two files in a tree of their own, so the repository's build/locks/
# is not touched.
set -u
fail() { echo "harness_lock.sh: $*" >&2; exit 1; }
: "${TESTS_DIR:?TESTS_DIR must name the tests directory}"
: "${CINCEL:?CINCEL must name the compiler under test}"
command -v flock > /dev/null 2>&1 || exit 0
scripts="$TESTS_DIR/../scripts"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/scripts" || exit 1
cp "$scripts/lib.sh" "$scripts/harnesslock.py" "$tmp/scripts/" || fail "cannot copy the lock code"
locks="$tmp/build/locks"

# sh: a harness named demo.sh holds demo.lock while it runs.
cat > "$tmp/scripts/demo.sh" << 'SH'
set -u
HARNESS=demo.sh
. "$(dirname -- "$0")/lib.sh"
echo started > "$1"
while [ ! -e "$2" ]; do sleep 0.05; done
SH
sh "$tmp/scripts/demo.sh" "$tmp/started" "$tmp/stop" &
pid=$!
n=0
while [ ! -e "$tmp/started" ]; do
    n=$((n + 1))
    [ "$n" -lt 400 ] || { touch "$tmp/stop"; fail "demo.sh did not start"; }
    sleep 0.05
done
flock -n "$locks/demo.lock" true && { touch "$tmp/stop"; fail "demo.lock is free while demo.sh runs"; }
flock -n "$locks/other.lock" true || { touch "$tmp/stop"; fail "another harness's lock is taken"; }
touch "$tmp/stop"
wait "$pid" || fail "demo.sh exited with $?"
flock -n "$locks/demo.lock" true || fail "demo.lock is still held after demo.sh exited"

# Python: hold(name) keeps <name>.lock until the process exits.
python3 - "$tmp/scripts" "$locks/pydemo.lock" << 'PY' || fail "harnesslock.hold does not hold its lock"
import subprocess
import sys
sys.path.insert(0, sys.argv[1])
import harnesslock
harnesslock.hold("pydemo")
busy = subprocess.run(["flock", "-n", sys.argv[2], "true"]).returncode
sys.exit(0 if busy != 0 else 1)
PY
flock -n "$locks/pydemo.lock" true || fail "pydemo.lock is still held after the process exited"
exit 0
