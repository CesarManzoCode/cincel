# Builds that share BUILDDIR at the same time (the gates of a verification
# run make check and build build/cincel in parallel) never see a partial
# object or binary: the Makefile writes every output under a name of its own
# and renames it over the target. A stand-in compiler stops half way through
# its first object and through the binary; meanwhile every target that
# exists must be whole and the binary executable, on a first build and on a
# rebuild over existing targets.
set -u
fail() { echo "make_shared_builddir.sh: $*" >&2; exit 1; }
tests=${TESTS_DIR:-$(cd "$(dirname "$0")/.." && pwd)}
root=$(cd "$tests/.." && pwd) || exit 1
[ -f "$root/Makefile" ] || fail "cannot find the Makefile next to tests/"
command -v make > /dev/null 2>&1 || fail "make not found"
tmp=$(mktemp -d) || exit 1
pid=
# On any exit, let a stopped stand-in finish before removing its directory.
cleanup() {
    : > "$tmp/go-compile"
    : > "$tmp/go-link"
    [ -z "$pid" ] || wait "$pid"
    rm -rf "$tmp"
}
trap cleanup EXIT
# The make of an outer make check must not pass its options on.
unset MAKEFLAGS MFLAGS MAKELEVEL MAKEOVERRIDES

FAKE_DIR=$tmp
export FAKE_DIR
cat > "$tmp/fakecc" << 'EOF'
#!/bin/sh
# Writes its -o output in two parts and, while go-<mode> is missing, stops
# between them; the binary becomes executable only at the end, as with ld.
out= mode=link
while [ $# -gt 0 ]; do
    case $1 in
    -o) out=$2; shift ;;
    -c) mode=compile ;;
    esac
    shift
done
[ -n "$out" ] || exit 2
printf '#!/bin/sh\n' > "$out" || exit 1
if [ ! -e "$FAKE_DIR/go-$mode" ]; then
    : > "$FAKE_DIR/paused-$mode"
    while [ ! -e "$FAKE_DIR/go-$mode" ]; do sleep 1; done
fi
printf 'echo whole\n' >> "$out" || exit 1
[ "$mode" = compile ] || chmod +x "$out"
EOF
chmod +x "$tmp/fakecc" || exit 1
printf '#!/bin/sh\necho whole\n' > "$tmp/whole"
b="$tmp/b"

# whole WHEN: every target that exists is complete; the binary is executable.
whole() {
    for f in "$b"/obj/*.o "$b/cincel"; do
        [ -e "$f" ] || continue
        cmp -s "$f" "$tmp/whole" || fail "$1: ${f#"$b"/} is partial"
    done
    [ ! -e "$b/cincel" ] || [ -x "$b/cincel" ] || fail "$1: cincel is not executable"
}

# wait_for FILE: waits up to 60 s for the stand-in to stop and create FILE.
wait_for() {
    n=0
    while [ ! -e "$1" ]; do
        kill -0 "$pid" 2> /dev/null || fail "make ended early: $(tail -3 "$tmp/make.log")"
        n=$((n + 1))
        [ "$n" -le 60 ] || fail "timed out waiting for ${1##*/}"
        sleep 1
    done
}

# round WHAT [MAKE-ARGS...]: one make into $b, checked at both stops.
round() {
    what=$1
    shift
    rm -f "$tmp"/paused-* "$tmp"/go-*
    make -C "$root" -j1 CC="$tmp/fakecc" BUILDDIR="$b" "$@" > "$tmp/make.log" 2>&1 &
    pid=$!
    wait_for "$tmp/paused-compile"
    whole "$what, writing an object"
    : > "$tmp/go-compile"
    wait_for "$tmp/paused-link"
    whole "$what, writing the binary"
    : > "$tmp/go-link"
    wait "$pid" || fail "$what: make exited with $?: $(tail -3 "$tmp/make.log")"
    pid=
    whole "$what, done"
    [ "$("$b/cincel")" = whole ] || fail "$what: the binary does not run"
}
round "first build"
round "rebuild" -B

left=$(cd "$b" && find . -name '*.tmp')
[ -z "$left" ] || fail "temporaries left in BUILDDIR: $left"
exit 0
