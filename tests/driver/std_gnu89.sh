# Language modes (vault/CONTRACT.md, sections 2.2, 2.4 and 2.5): with
# -std=gnu89 (also c89, c90, -ansi) an implicit function declaration, an
# implicit int and an untyped K&R parameter are warnings and the program
# runs; with -std=c11 (and c99) each is an error with status 1 and no
# output; -fpermissive turns them back into warnings. The keywords follow
# the mode: `typeof` and `inline` are plain identifiers in -std=c89.
set -u
fail() { echo "std_gnu89.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1

cat > implicit.c <<'SRC'
main()
{
    return twice(21) != 42;
}
twice(x)
{
    return x * 2;
}
SRC

cat > kr.c <<'SRC'
static count = 3;
add(a, b)
    long b;
{
    return a + b + count;
}
int main(void) { return add(1, 2l) != 6; }
SRC

for mode in -std=gnu89 -std=c89 -std=c90 -ansi; do
    rm -f p
    "$CINCEL" $mode implicit.c -o p 2> err || fail "$mode rejected implicit.c: $(cat err)"
    grep -q "warning: implicit declaration of function 'twice'" err ||
        fail "$mode: no implicit declaration warning: $(cat err)"
    grep -q 'warning:' err || fail "$mode: no warning for implicit int"
    ./p || fail "$mode: implicit.c returned $?"

    rm -f p
    "$CINCEL" $mode kr.c -o p 2> err || fail "$mode rejected kr.c: $(cat err)"
    grep -q "warning:.*'a'" err || fail "$mode: no warning for the untyped parameter: $(cat err)"
    ./p || fail "$mode: kr.c returned $?"
done

for mode in -std=c11 -std=gnu11 -std=c99 -std=gnu99 -std=c17; do
    for src in implicit.c kr.c; do
        rm -f p
        "$CINCEL" $mode "$src" -o p 2> err
        code=$?
        [ "$code" -eq 1 ] || fail "$mode $src exited with $code, expected 1"
        grep -q 'error:' err || fail "$mode $src: no error message"
        [ -e p ] && fail "$mode $src left an output file"
    done
done
"$CINCEL" -std=c11 implicit.c -o p 2> err
grep -q "error: implicit declaration of function 'twice'" err ||
    fail "-std=c11: wrong message: $(cat err)"

for src in implicit.c kr.c; do
    rm -f p
    "$CINCEL" -std=c11 -fpermissive "$src" -o p 2> err || fail "-fpermissive rejected $src"
    grep -q 'warning:' err || fail "-fpermissive $src: no warning"
    ./p || fail "-fpermissive $src returned $?"
done

# A prototype-less K&R definition with declared types is valid C11.
cat > kr11.c <<'SRC'
static long mix(a, b, c) int a; long b; double c; { return a + b + (long)c; }
int main(void) { return mix(1, 2l, 3.0) != 6; }
SRC
"$CINCEL" -std=c11 kr11.c -o p || fail "-std=c11 rejected a K&R definition"
./p || fail "kr11.c returned $?"

# Keywords per mode.
cat > words.c <<'SRC'
int main(void)
{
    int typeof = 1, inline = 2, asm = 3;
    return typeof + inline + asm != 6;
}
SRC
"$CINCEL" -std=c89 words.c -o p || fail "-std=c89 does not accept typeof/inline/asm as names"
./p || fail "words.c returned $?"
"$CINCEL" -std=gnu89 words.c -o p 2> /dev/null && fail "-std=gnu89 accepted typeof as a name"

cat > gnu.c <<'SRC'
static __inline__ int one(void) { return 1; }
int main(void)
{
    typeof(one()) a = one();
    __typeof__(a) b = ({ int t = a; t + 1; });
    switch (b) { case 0 ... 1: return 1; case 2 ... 3: return 0; }
    return 2;
}
SRC
for mode in -std=gnu89 -std=gnu99 -std=gnu11 -std=gnu17; do
    "$CINCEL" $mode gnu.c -o p || fail "$mode rejected the GNU syntax"
    ./p || fail "$mode: gnu.c returned $?"
done
for mode in -std=c89 -std=c99 -std=c11 -ansi; do
    "$CINCEL" $mode -Dtypeof=__typeof__ gnu.c -o p || fail "$mode rejected __typeof__ and friends"
    ./p || fail "$mode: gnu.c returned $?"
done
exit 0
