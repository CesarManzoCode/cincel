# A call to an undeclared function is an error in C99 and later, and a
# warning with an int-returning external declaration in C89 or with
# -fpermissive (vault/CONTRACT.md, section 2.5).
set -u
fail() { echo "implicit_function.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1
cat > i.c <<'SRC'
int main(void) { return f(2) - 5; }
int f(int x) { return x + 3; }
SRC

"$CINCEL" i.c -o prog 2> err
code=$?
[ "$code" -eq 1 ] || fail "C11 exited with $code, expected 1"
grep -q "implicit declaration of function 'f'" err || fail "C11 message missing"
[ -e prog ] && fail "C11 left an output file"

for opt in -std=c89 -fpermissive; do
    rm -f prog
    "$CINCEL" $opt i.c -o prog 2> err || fail "$opt did not compile"
    grep -q "warning: implicit declaration of function 'f'" err ||
        fail "$opt gave no warning"
    ./prog || fail "$opt: the program exited with $?"
done
exit 0
