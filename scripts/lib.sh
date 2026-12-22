# Shared setup for the sh harnesses (vault/CONTRACT.md, section 6).
# Sourced, not run. Sets ROOT (the repository), VERIFY (build/verify) and
# CINCEL (from the environment, default build/cincel, made absolute so the
# harness may change directory), takes the harness's lock, and defines
# need() and die(). A harness
# that builds its own cincel sets OWN_CINCEL=1 before sourcing, and then
# CINCEL need not exist yet.

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd) || exit 1
VERIFY="$ROOT/build/verify"
CINCEL=${CINCEL:-build/cincel}
case $CINCEL in
/*) ;;
*/*) CINCEL="$(pwd)/$CINCEL" ;;
*) CINCEL=$(command -v "$CINCEL") || CINCEL="$ROOT/build/$CINCEL" ;;
esac
export CINCEL
mkdir -p "$VERIFY" || exit 1

# One run of each harness at a time: two runs of the same harness (two
# checkers started together, or make verify beside a single harness) share
# its directories under build/ and would delete or overwrite each other's
# files. The second run waits on build/locks/<harness>.lock, held on file
# descriptor 9 until the harness exits. Without flock there is no wait.
if command -v flock > /dev/null 2>&1; then
    mkdir -p "$ROOT/build/locks" || exit 1
    exec 9> "$ROOT/build/locks/${HARNESS%.sh}.lock" || exit 1
    flock 9 || exit 1
fi

# need TOOL...: exit 77 if a system tool is missing.
need() {
    for tool in "$@"; do
        command -v "$tool" > /dev/null 2>&1 || {
            echo "$HARNESS: missing tool: $tool" >&2
            exit 77
        }
    done
}

# die MESSAGE: the criterion is not met.
die() {
    echo "$HARNESS: FAIL: $*" >&2
    exit 1
}

[ -n "${OWN_CINCEL:-}" ] || [ -x "$CINCEL" ] || die "$CINCEL is not an executable (run make first)"
