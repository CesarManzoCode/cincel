# The rest of the cc interface of vault/CONTRACT.md, section 2.4: several
# units on one command line, .o and .a inputs, -l after the objects,
# -pthread, -v with the commands it runs, -dumpmachine, and the flags that
# are accepted and ignored without a word on standard error.
set -u
fail() { echo "driver_options.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1

printf 'int fa(void) { return 1; }\n' > a.c
printf 'int fb(void) { return 2; }\n' > b.c
printf 'int fc(void) { return 3; }\n' > c.c
cat > main.c <<'SRC'
#include <math.h>
int fa(void), fb(void), fc(void);
int main(void) { return fa() + fb() + fc() != 6 || sqrt(16.0) != 4.0; }
SRC

# Several units: -c gives one object each; linking takes C, .o and .a.
"$CINCEL" -c a.c b.c c.c || fail "-c with three units failed"
[ -f a.o ] && [ -f b.o ] && [ -f c.o ] || fail "-c did not write a.o b.o c.o: $(ls)"
"$CINCEL" -c a.c b.c -o x.o 2> err && fail "-c -o with two units was accepted"
grep -q 'error' err || fail "-c -o with two units: no message"
[ -e x.o ] && fail "-c -o with two units wrote x.o"

command -v ar > /dev/null 2>&1 || fail "ar not found"
ar rcs libbc.a b.o c.o || fail "ar failed"
"$CINCEL" main.c a.o libbc.a -lm -o p1 || fail "linking main.c a.o libbc.a failed"
./p1 || fail "p1 returned $?"
"$CINCEL" main.c a.c -L. -lbc -lm -o p2 || fail "linking with -L. -lbc failed"
./p2 || fail "p2 returned $?"
"$CINCEL" -S a.c b.c || fail "-S with two units failed"
[ -f a.s ] && [ -f b.s ] || fail "-S did not write a.s and b.s"

# -pthread defines _REENTRANT and links the thread library.
cat > t.c <<'SRC'
#include <pthread.h>
#ifndef _REENTRANT
#error "-pthread does not define _REENTRANT"
#endif
static void *run(void *p) { *(int *)p += 1; return p; }
int main(void)
{
    int v = 41;
    pthread_t t;
    if (pthread_create(&t, 0, run, &v) != 0 || pthread_join(t, 0) != 0) return 1;
    return v != 42;
}
SRC
"$CINCEL" -pthread t.c -o t || fail "-pthread failed"
./t || fail "the threaded program returned $?"
"$CINCEL" -### -pthread t.c -o t 2> cmd || fail "-### -pthread failed"
grep '^ *"ld"' cmd | grep -q '"-lpthread"' || fail "-pthread does not add -lpthread"

# -v prints the version and every command, and neither names gcc or clang.
"$CINCEL" -v main.c a.c b.o c.o -lm -o p3 2> v.err || fail "-v failed: $(cat v.err)"
grep -q '^cincel ' v.err || fail "-v did not print the version"
grep -q '^ *"as"' v.err || fail "-v did not print the as command: $(cat v.err)"
grep -q '^ *"ld"' v.err || fail "-v did not print the ld command"
if grep -Eq 'gcc|clang' v.err; then fail "-v mentions gcc or clang: $(cat v.err)"; fi

[ "$("$CINCEL" -dumpmachine)" = "x86_64-linux-gnu" ] || fail "-dumpmachine"
"$CINCEL" -dumpversion > /dev/null || fail "-dumpversion"

# Accepted and ignored, silently.
for flag in -w -Wall -Wextra -Werror -Wno-unused-parameter -Wstrict-prototypes \
    -Wl,--as-needed -g -g3 -ggdb -gdwarf-4 -fno-strict-aliasing -fstack-protector-strong \
    -fvisibility=hidden -fno-common -fwrapv -fexceptions -fdiagnostics-color=never \
    -m64 -march=x86-64 -mtune=generic -pipe -pedantic -pedantic-errors \
    -fPIC -fpic -fPIE -fpie -fno-pic -fno-pie -O -O0 -O1 -O2 -O3 -Os \
    -no-pie -std=gnu11 -std=c17; do
    "$CINCEL" $flag -c a.c -o f.o 2> err || fail "$flag was rejected: $(cat err)"
    [ -s err ] && fail "$flag printed: $(cat err)"
    [ -f f.o ] || fail "$flag wrote no object"
    rm -f f.o
done
exit 0
