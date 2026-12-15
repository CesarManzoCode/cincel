# The compiler probes and build steps of the real projects of section 7
# and of Lua and zlib, written here from what their configure scripts and
# makefiles do with CC=cincel: compile, preprocess, link and -c -o into a
# subdirectory as autoconf does; the constructs of autoconf 2.72's C11 test;
# the -E pipeline of libpng's .dfn files; the pthread flags AX_PTHREAD
# tries; zlib's shared library with a soname and a version script; Lua's
# -Wl,-E program loading a module that calls back into it; libtool's static
# archives; and _FILE_OFFSET_BITS=64 without __REDIRECT (bzip2).
set -u
fail() { echo "project_probes.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1
CC=$CINCEL
for tool in ar ranlib readelf; do
    command -v "$tool" > /dev/null 2>&1 || fail "$tool not found"
done

must_fail() {
    "$@" > /dev/null 2>&1
    code=$?
    [ "$code" -eq 1 ] || fail "expected status 1 from '$*', got $code"
}

# --- compile, preprocess, link, -c -o in a subdirectory ---------------------
printf 'int foo() { return 0; }\n' > ztest.c
"$CC" -c ztest.c 2> err || fail "an old-style definition does not compile"
[ -s err ] && fail "a clean compile wrote to stderr: $(cat err)"
printf '#error error\n' > zerr.c
must_fail "$CC" -c zerr.c
printf '#include <stdio.h>\nint main(void) { puts("ok"); return 0; }\n' > hello.c
"$CC" -E hello.c > hello.i || fail "-E failed"
grep -q 'puts' hello.i || fail "-E lost the text"
if grep -v '^# [0-9]' hello.i | grep -q '^ *#'; then fail "-E left a directive"; fi
"$CC" -c hello.i -o hello_i.o || fail "a .i file does not compile"
"$CC" -o hello hello.c || fail "link failed"
[ "$(./hello)" = ok ] || fail "the program printed the wrong text"
mkdir -p sub/deeper
cp hello.c sub/deeper/hello.c
"$CC" -c -o sub/deeper/hello.o sub/deeper/hello.c || fail "-c -o into a subdirectory failed"
[ -f sub/deeper/hello.o ] || fail "-c -o wrote nothing"
[ -e hello.o ] && fail "-c -o also wrote ./hello.o"
"$CC" -o sub/deeper/prog sub/deeper/hello.o || fail "linking from a subdirectory failed"
[ "$(sub/deeper/prog)" = ok ] || fail "the subdirectory program failed"
# AC_PROG_CPP: a missing header fails; standard input with `-`.
printf '#include <ac_nonexistent.h>\n' > cpp2.c
must_fail "$CC" -E cpp2.c
printf '#define X 42\nX\n' | "$CC" -E - > stdin.i || fail "-E - failed"
grep -q '^42$' stdin.i || fail "-E - did not expand: $(cat stdin.i)"

# --- the C11 test of autoconf 2.72 and 2.73 ---------------------------------
cat > c11.c <<'SRC'
#include <stddef.h>
#include <stdlib.h>
#if !defined __STDC_VERSION__ || __STDC_VERSION__ < 201112L
# error "not C11"
#endif
char _Alignas(double) by_type;
char _Alignas(0) no_alignment;
extern char later;
char _Alignas(0) _Alignas(int) later;
enum { A1 = _Alignof(int), A2 = _Alignof(int[10]), A3 = _Alignof(char) };
_Static_assert(0 < -_Alignof(int), "_Alignof is unsigned");
int _Noreturn spin(void) { for (;;) continue; }
struct with_assert { int x; _Static_assert(sizeof(int) <= sizeof(long), "in a struct"); long y; };
#define u8 not a string prefix!
char const text[] = u8"plain" "joined";
typedef long *lp;
typedef long int *lp;
typedef lp lp;
struct anon {
    union { struct { int i; int j; }; struct { int k; long l; } w; };
    int m;
} v1;
int main(int argc, char **argv)
{
    _Static_assert(offsetof(struct anon, i) == offsetof(struct anon, w.k), "anonymous union");
    v1.i = 2;
    v1.w.k = 5;
    char *restrict p = argv[0];
    (void)p;
    (void)argc;
    return v1.i != 5 || sizeof text != 12 || (size_t)&later % _Alignof(int) != 0;
}
SRC
"$CC" c11.c -o c11 || fail "the C11 test does not compile"
./c11 || fail "the C11 test exited with $?"

# --- libpng: .dfn files through -E and awk ----------------------------------
cat > dfn.c <<'SRC'
#define PNG_EXPORTA(ordinal, type, name, args, attributes)\
        PNG_DFN "@" SYMBOL_PREFIX "@@" name "@ @" ordinal "@"
#define PNG_EXPORT(ordinal, type, name, args) PNG_EXPORTA(ordinal, type, name, args, )
PNG_DFN_START_SORT 2
PNG_EXPORT(1, int, png_first, (void));
PNG_EXPORTA(2, int, png_second, (int a,
    int b,
    int c), attr);
PNG_DFN "/* version @" PNGLIB_VERSION "@ */"
PNG_DFN_END_SORT
SRC
"$CC" -E -DSYMBOL_PREFIX= -DPNGLIB_VERSION=1.6.59 dfn.c > dfn.i || fail "-E of a .dfn file failed"
# Each expansion on the line of its macro name, the string literals kept
# apart (dfn.awk deletes the @" and "@ between them).
grep -Eq '^PNG_DFN +"@" +"@@" +png_first +"@ @" +1 +"@" *;?$' dfn.i ||
    fail "png_first is not one PNG_DFN line: $(cat dfn.i)"
grep -Eq '^PNG_DFN +"@" +"@@" +png_second +"@ @" +2 +"@" *;?$' dfn.i ||
    fail "a multi-line invocation was split: $(cat dfn.i)"
grep -Eq '^PNG_DFN +"/\* version @" +1\.6\.59 +"@ \*/"$' dfn.i ||
    fail "strings were changed: $(cat dfn.i)"
grep -q '^PNG_DFN_START_SORT 2$' dfn.i || fail "PNG_DFN_START_SORT moved"
if grep '^#' dfn.i | grep -qv '^# [0-9]'; then fail "-E left a line starting with # that is not a marker"; fi

# --- AX_PTHREAD: only -pthread defines _REENTRANT ---------------------------
cat > pth.c <<'SRC'
#include <pthread.h>
#if !defined(_REENTRANT)
# error "_REENTRANT must be defined"
#endif
static void *run(void *p) { return p; }
int main(void)
{
    pthread_t t;
    void *r;
    int x = 3;
    if (pthread_create(&t, 0, run, &x) || pthread_join(t, &r)) return 1;
    return r != &x;
}
SRC
must_fail "$CC" pth.c -o pth
"$CC" -pthread pth.c -o pth || fail "-pthread failed"
./pth || fail "the -pthread program failed"
for flag in -Kthread -pthreads -mthreads --thread-safe -mt; do
    must_fail "$CC" $flag pth.c -o pth
done

# --- zlib: PIC objects, a shared library with soname and version script ------
cat > zl.c <<'SRC'
int zl_hidden_helper(int x) { return x * 3; }
int zl_version(void) { return 14; }
int zl_triple(int x) { return zl_hidden_helper(x); }
SRC
cat > zl.map <<'SRC'
ZL_1.0 {
  global:
    zl_version;
    zl_triple;
  local:
    *;
};
SRC
mkdir -p objs
"$CC" -O -DPIC -c -o objs/zl.o zl.c || fail "the PIC object failed"
mv objs/zl.o zl.lo || exit 1
"$CC" -shared -O -Wl,-soname,libzl.so.1,--version-script,zl.map -o libzl.so.1.4 zl.lo -lc ||
    fail "the shared library with a version script failed"
readelf -d libzl.so.1.4 | grep -q 'SONAME.*\[libzl\.so\.1\]' || fail "no soname"
if readelf --dyn-syms libzl.so.1.4 | grep -q zl_hidden_helper; then
    fail "the version script did not hide zl_hidden_helper"
fi
ln -s libzl.so.1.4 libzl.so.1
cat > zmain.c <<'SRC'
int zl_version(void);
int zl_triple(int);
int main(void) { return zl_version() != 14 || zl_triple(5) != 15; }
SRC
"$CC" -O -c -o zmain.o zmain.c || fail "zmain.c failed"
"$CC" -O -o zmainsh zmain.o -L. libzl.so.1.4 || fail "linking with libzl.so.1.4 by name failed"
LD_LIBRARY_PATH=$tmp ./zmainsh || fail "the program linked to libzl.so.1.4 failed"

# --- Lua: -Wl,-E -ldl, a module that calls back into the program ------------
cat > host.c <<'SRC'
#include <dlfcn.h>
#include <stdio.h>
int host_counter;
int host_bump(int by) { host_counter += by; return host_counter; }
typedef int (*open_fn)(int);
int main(int argc, char **argv)
{
    (void)argc;
    void *h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!h) { fprintf(stderr, "%s\n", dlerror()); return 1; }
    open_fn f = (open_fn)dlsym(h, "luaopen_mod");
    if (!f) return 2;
    if (f(4) != 4 || f(3) != 7 || host_counter != 7) return 3;
    return dlclose(h) != 0;
}
SRC
cat > mod.c <<'SRC'
int host_bump(int by);
int luaopen_mod(int by) { return host_bump(by); }
SRC
"$CC" -std=gnu99 -O2 -Wall -Wextra -DLUA_USE_LINUX -c host.c -o host.o || fail "host.c failed"
"$CC" -o host host.o -lm -Wl,-E -ldl || fail "linking with -Wl,-E -ldl failed"
readelf --dyn-syms host | grep -q host_bump || fail "-Wl,-E did not export host_bump"
"$CC" -shared -fPIC -o mod.so mod.c || fail "the module failed"
./host "$tmp/mod.so" || fail "the module could not call back into the program ($?)"

# --- libtool: static archives, -V for the vendor checks ---------------------
"$CC" -V > vendor.txt 2>&1
[ $? -eq 1 ] || fail "-V did not fail with status 1"
if grep -Eq 'Sun|Intel|Portland' vendor.txt; then fail "-V names another compiler"; fi
mkdir -p .libs
printf 'int lib_add(int a, int b) { return a + b; }\n' > ladd.c
printf '#include <math.h>\nint lib_floor(double d) { return (int)floor(d); }\n' > lfloor.c
"$CC" -DHAVE_CONFIG_H -I. -g -c ladd.c -o .libs/ladd.o || fail "ladd.c failed"
"$CC" -DHAVE_CONFIG_H -I. -g -c lfloor.c -o .libs/lfloor.o || fail "lfloor.c failed"
ar cr .libs/libl.a .libs/ladd.o .libs/lfloor.o || fail "ar failed"
ranlib .libs/libl.a || fail "ranlib failed"
printf 'int lib_add(int, int);\nint lib_floor(double);\nint main(void) { return lib_add(2, 3) != 5 || lib_floor(2.5) != 2; }\n' > lmain.c
"$CC" -g -c lmain.c -o lmain.o || fail "lmain.c failed"
"$CC" -g -o lmain lmain.o ./.libs/libl.a -lm || fail "linking with a static archive failed"
./lmain || fail "the program linked with the archive failed"

# --- bzip2: _FILE_OFFSET_BITS=64 without __REDIRECT -------------------------
cat > lfs.c <<'SRC'
#include <stdio.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#define MY_STAT stat
#define MY_LSTAT lstat
int main(int argc, char **argv)
{
    struct MY_STAT st;
    (void)argc;
    if (sizeof(off_t) != 8) return 1;
    if (MY_LSTAT(argv[0], &st) != 0 || !S_ISREG(st.st_mode)) return 2;
    FILE *f = fopen(argv[0], "rb");
    if (!f) return 3;
    if (fseeko(f, 0, SEEK_END) != 0 || ftello(f) != st.st_size) return 4;
    if (fstat(fileno(f), &st) != 0) return 5;
    return fclose(f) != 0;
}
SRC
"$CC" -Wall -Winline -O2 -g -D_FILE_OFFSET_BITS=64 -o lfs lfs.c || fail "_FILE_OFFSET_BITS=64 failed"
./lfs || fail "the large-file program exited with $?"

# --- flags the projects pass that cincel accepts and ignores ----------------
"$CC" -fvisibility=hidden -Werror -Wno-psabi -fno-strict-aliasing -c ztest.c -o vis.o ||
    fail "an accepted flag was rejected"
exit 0
