# The probes that a configure script of autoconf 2.72, libtool and
# automake's depcomp run with CC=cincel, written here from their
# behaviour: version queries, executable and object extensions, the "are we
# gcc" test (which must fail, since __GNUC__ is not defined), -g, the C11
# test program without options, the preprocessor (-E) test, header, type,
# size and function checks, -c -o, gcc3-style dependency tracking, and the
# nm pipe of libtool. Every compile that should fail must fail with status
# 1 and nothing worse.
set -u
fail() { echo "autoconf_probes.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1
CC=$CINCEL

must_fail() {
    "$@" > /dev/null 2>&1
    code=$?
    [ "$code" -eq 1 ] || fail "expected status 1 from '$*', got $code"
}

# Version queries: --version and -v succeed; -V, -qversion and -version are
# unknown options (status 1); none mentions gcc or clang.
for opt in --version -v; do
    "$CC" $opt > out 2>&1 || fail "$opt failed"
    if grep -Eq 'gcc|clang' out; then fail "$opt mentions gcc or clang"; fi
done
for opt in -V -qversion -version; do
    must_fail "$CC" $opt
done

# Default output name, executable and object extensions.
printf 'int main(void) { return 0; }\n' > conftest.c
"$CC" conftest.c || fail "plain compile failed"
[ -x a.out ] || fail "no a.out"
./a.out || fail "a.out failed"
"$CC" -o conftest conftest.c || fail "-o conftest failed"
./conftest || fail "conftest failed"
"$CC" -c conftest.c || fail "-c failed"
[ -f conftest.o ] || fail "no conftest.o"
"$CC" -g -c conftest.c || fail "-g failed"
"$CC" -g -O2 -o conftest conftest.c || fail "-g -O2 failed"

# Not gcc.
printf 'int main(void) {\n#ifndef __GNUC__\n choke me\n#endif\n return 0; }\n' > gnu.c
must_fail "$CC" -c gnu.c

# The C11 test program, without options.
cat > c11.c <<'SRC'
#include <stdalign.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdnoreturn.h>
#include <string.h>
#include <inttypes.h>
#include <wchar.h>
#include <stdio.h>

// Line comments, long long, restrict, inline, flexible arrays.
static long long big = 9223372036854775807LL;
struct flex { size_t n; double d[]; };
static inline int add(int *restrict a, const int *restrict b) { return *a + *b; }
static void vcopy(int n, ...)
{
    va_list a, b;
    va_start(a, n);
    va_copy(b, a);
    for (int i = 0; i < n; i++) (void)va_arg(b, int);
    va_end(b);
    va_end(a);
}
static int sum_vla(int n, int m, int a[n][m]) { int s = 0; for (int i = 0; i < n; i++) s += a[i][m - 1]; return s; }

// C11: alignment, noreturn, static assertions, anonymous members, generic,
// unicode strings.
static alignas(16) char aligned_buf[32];
_Static_assert(alignof(max_align_t) >= 8, "max_align_t");
static noreturn void die(void) { exit(1); }
struct anon { union { int i; float f; }; struct { int x, y; }; };
#define kind(x) _Generic((x), int: 1, double: 2, default: 0)

int main(int argc, char **argv)
{
    bool ok = true;
    int a = 1, b = 2;
    ok &= add(&a, &b) == 3;
    int dyn[argc + 2][3];
    for (int i = 0; i < argc + 2; i++) dyn[i][2] = i;
    ok &= sum_vla(argc + 2, 3, dyn) == 3;
    struct flex *f = malloc(sizeof *f + 2 * sizeof(double));
    f->n = 2; f->d[1] = 0.5;
    ok &= f->d[1] == 0.5;
    free(f);
    struct { int a, b; } s = { .b = 3 };
    ok &= s.a == 0 && s.b == 3 && big > 0;
    vcopy(2, 1, 2);
    ok &= ((uintptr_t)aligned_buf % 16) == 0;
    struct anon an = { .i = 5, .x = 1, .y = 2 };
    ok &= an.i + an.x + an.y == 8;
    ok &= kind(1) == 1 && kind(1.0) == 2 && kind('c') == 1;
    char *u8s = u8"é";
    ok &= strlen(u8s) == 2;
    wchar_t w = L'x';
    ok &= w == L'x' && (int)sizeof(u"a") == 4 && (int)sizeof(U"a") == 8;
    ok &= strcmp(__func__, "main") == 0;
    printf("%" PRId64 "\n", (int64_t)1);
    if (!ok) die();
    (void)argv;
    return 0;
}
SRC
"$CC" c11.c -o c11 || fail "the C11 test program does not compile"
out=$(./c11) || fail "the C11 test program exited with $?"
[ "$out" = "1" ] || fail "the C11 test program printed '$out'"

# The preprocessor test: an accepted and a missing header.
printf '#include <limits.h>\n\t\t     Syntax error\n' > cpp1.c
"$CC" -E cpp1.c > cpp1.i || fail "-E with <limits.h> failed"
grep -q 'Syntax error' cpp1.i || fail "-E lost the text"
printf '#include <ac_nonexistent.h>\n' > cpp2.c
must_fail "$CC" -E cpp2.c

# Header checks with the default includes.
cat > hdr.c <<'SRC'
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include <stdint.h>
#include <strings.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wchar.h>
#include <limits.h>
#include <fcntl.h>
#include <dlfcn.h>
#include <pthread.h>
int main(void) { return 0; }
SRC
"$CC" -c hdr.c -o hdr.o || fail "the default includes do not compile"

# Sizes and type checks by compile-time array bounds.
for cond in 'sizeof(long) == 8' 'sizeof(void *) == 8' '(long)(sizeof(off_t)) <= 8' \
    "sizeof(size_t) == sizeof(unsigned long)"; do
    printf '#include <sys/types.h>\n#include <stddef.h>\nint main(void) { static int t[1 - 2 * !(%s)]; t[0] = 0; return t[0]; }\n' "$cond" > size.c
    "$CC" -c size.c -o size.o || fail "true size check rejected: $cond"
done
printf 'int main(void) { static int t[1 - 2 * !(sizeof(long) == 4)]; t[0] = 0; return t[0]; }\n' > size.c
must_fail "$CC" -c size.c -o size.o
printf '#include <sys/types.h>\nint main(void) { if (sizeof (ssize_t)) return 0; ; return 0; }\n' > type.c
"$CC" -c type.c -o type.o || fail "type check failed"
printf '#include <sys/types.h>\nint main(void) { if (sizeof ((ssize_t))) return 0; ; return 0; }\n' > type2.c
must_fail "$CC" -c type2.c -o type2.o

# Function checks: declared with a dummy prototype, linked against the libc.
for fn in malloc strdup memmove dlopen pthread_create; do
    cat > func.c <<SRC
#define $fn innocuous_$fn
#include <limits.h>
#undef $fn
char $fn (void);
#if defined __stub_$fn || defined __stub___$fn
choke me
#endif
int main (void) { return $fn (); }
SRC
    "$CC" -o func func.c || fail "function check for $fn failed"
done
sed 's/pthread_create/cincel_no_such_function/g' func.c > nofunc.c
must_fail "$CC" -o nofunc nofunc.c
[ -e nofunc ] && fail "a failed link left an executable"

# inline keyword detection.
for kw in inline __inline__ __inline; do
    printf 'typedef int foo_t;\nstatic %s foo_t static_foo (void) {return 0; }\n%s foo_t foo (void) {return 0; }\n' "$kw" "$kw" > inl.c
    "$CC" -c inl.c -o inl.o || fail "inline check with $kw failed"
done

# automake: -c -o into a subdirectory, and gcc3-style dependency tracking.
mkdir -p sub
cp conftest.c sub/conftest.c
"$CC" -c sub/conftest.c -o sub/conftest2.o || fail "-c -o failed"
[ -f sub/conftest2.o ] || fail "-c -o wrote nothing"
printf '#include "conftst1.h"\nint x;\n' > sub/dep.c
: > sub/conftst1.h
"$CC" -MT sub/dep.o -MD -MP -MF sub/dep.TPo -c -o sub/dep.o sub/dep.c || fail "depcomp gcc3 mode failed"
grep -q '^sub/dep\.o:' sub/dep.TPo || fail "dependency target: $(cat sub/dep.TPo)"
grep -q 'conftst1\.h' sub/dep.TPo || fail "dependency on the header missing"
grep -q '^sub/conftst1\.h:' sub/dep.TPo || fail "no phony target for the header"

# libtool: the global symbol pipe over nm, and a link with the table.
command -v nm > /dev/null 2>&1 || fail "nm not found"
cat > sym.c <<'SRC'
char nm_test_var;
void nm_test_func(void) {}
void nm_test_func2(void) {}
int main(void) { nm_test_var = 'a'; nm_test_func(); return 0; }
SRC
"$CC" -c sym.c -o sym.o || fail "sym.c failed"
nm sym.o | grep -q ' [BCD] nm_test_var$' || fail "nm does not list nm_test_var: $(nm sym.o)"
nm sym.o | grep -q ' T nm_test_func$' || fail "nm does not list nm_test_func"
cat > table.c <<'SRC'
extern char nm_test_var;
extern void nm_test_func(void);
typedef struct { const char *name; void *address; } lt_dlsymlist;
const lt_dlsymlist lt__PROGRAM__LTX_preloaded_symbols[] = {
    { "@PROGRAM@", (void *) 0 },
    {"nm_test_var", (void *) &nm_test_var},
    {"nm_test_func", (void *) &nm_test_func},
    {0, (void *) 0}
};
SRC
"$CC" -c table.c -o table.o || fail "the libtool symbol table does not compile"
"$CC" -o conftest sym.o table.o || fail "the libtool symbol table does not link"
./conftest || fail "the libtool test program failed"
exit 0
