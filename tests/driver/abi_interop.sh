# Interoperation with objects of another compiler (vault/CONTRACT.md,
# section 2.7): one program in two units, lib.c and main.c, built four ways
# (both by the reference compiler `cc`, which gives the expected output;
# main by cincel and lib by cc; main by cc and lib by cincel; both by
# cincel). Every mixed build must print exactly what the reference prints.
#
# The units call each other in both directions with structures and unions
# by value of 1 to 32 bytes (INTEGER, SSE, mixed, partial eightbytes,
# arrays and nested records inside, bit-fields, MEMORY, long double alone
# and with company), as arguments in registers and, past nine of them, on
# the stack, as results, and through function pointers; scalars of every
# class including long double and unsigned long conversions; variadic calls
# with all of those, and a va_list made by one compiler and read by the
# other; and thread-local objects defined in one unit and used in the
# other (initial-exec) or in their own (local-exec).
#
# REF_CC names the reference compiler (default cc).
set -u
fail() { echo "abi_interop.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
REF=${REF_CC:-cc}
command -v "$REF" >/dev/null 2>&1 || fail "no reference compiler '$REF' in PATH"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1

cat > t.h <<'SRC'
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define P_I(x) printf(" %ld", (long)(x))
#define P_U(x) printf(" %lu", (unsigned long)(x))
#define P_D(x) printf(" %a", (double)(x))
#define P_L(x) printf(" %La", (long double)(x))
#define EACH(n) for (int j = 0; j < (n); j++)

typedef struct S1 { char a; } S1;
typedef struct S2 { short a; } S2;
typedef struct S3 { char a[3]; } S3;
typedef struct S4f { float a; } S4f;
typedef struct S5 { char a[5]; } S5;
typedef struct S6 { short a; char b[4]; } S6;
typedef struct S7 { char a[7]; } S7;
typedef struct S8 { int a; short b; char c; } S8;
typedef struct S8f { float a, b; } S8f;
typedef struct S8m { float a; int b; } S8m;
typedef struct S9 { char a[9]; } S9;
typedef struct S10 { short a[5]; } S10;
typedef struct S12f { float a, b, c; } S12f;
typedef struct S12m { int a; float b, c; } S12m;
typedef struct S12n { float a; int b; float c; } S12n;
typedef struct S13 { float f; char c[9]; } S13;
typedef struct S15 { char a[15]; } S15;
typedef struct S16d { double a, b; } S16d;
typedef struct S16dl { double a; long b; } S16dl;
typedef struct S16ld { long a; double b; } S16ld;
typedef struct S16f4 { float a[4]; } S16f4;
typedef struct S16x { long double x; } S16x;
typedef struct S16bf { long long a : 40; unsigned char b; double d; } S16bf;
typedef struct Snest { struct { float x, y; } p; int k; } Snest;
typedef struct SBF { unsigned a : 3, b : 5; int c : 20; } SBF;
typedef struct S20 { int a[5]; } S20;
typedef struct S24 { double a, b, c; } S24;
typedef struct S24m { char c; double d; long l; } S24m;
typedef struct S32 { long a[4]; } S32;
typedef struct S32x { long double x; int i; } S32x;
typedef struct SUB { float a; int : 32; float b; } SUB;
typedef union U8 { int i; double d; } U8;
typedef union U8f { float f[2]; double d; } U8f;
typedef union U16 { long double x; char c; } U16;
typedef union U12 { char c[12]; float f; } U12;

static void fill_S1(S1 *v, int s) { v->a = (char)(s + 1); }
static void show_S1(S1 v) { P_I(v.a); }
static void fill_S2(S2 *v, int s) { v->a = (short)(s * 300 - 7); }
static void show_S2(S2 v) { P_I(v.a); }
static void fill_S3(S3 *v, int s) { EACH(3) v->a[j] = (char)(s * 3 + j); }
static void show_S3(S3 v) { EACH(3) P_I(v.a[j]); }
static void fill_S4f(S4f *v, int s) { v->a = s + 0.25f; }
static void show_S4f(S4f v) { P_D(v.a); }
static void fill_S5(S5 *v, int s) { EACH(5) v->a[j] = (char)(s - j * 7); }
static void show_S5(S5 v) { EACH(5) P_I(v.a[j]); }
static void fill_S6(S6 *v, int s) { v->a = (short)(-s * 99); EACH(4) v->b[j] = (char)(s + j); }
static void show_S6(S6 v) { P_I(v.a); EACH(4) P_I(v.b[j]); }
static void fill_S7(S7 *v, int s) { EACH(7) v->a[j] = (char)(s * 5 + j); }
static void show_S7(S7 v) { EACH(7) P_I(v.a[j]); }
static void fill_S8(S8 *v, int s) { v->a = s * 100001; v->b = (short)-s; v->c = (char)(s + 2); }
static void show_S8(S8 v) { P_I(v.a); P_I(v.b); P_I(v.c); }
static void fill_S8f(S8f *v, int s) { v->a = s * 1.5f; v->b = -s / 4.0f; }
static void show_S8f(S8f v) { P_D(v.a); P_D(v.b); }
static void fill_S8m(S8m *v, int s) { v->a = s + 0.125f; v->b = -s * 3; }
static void show_S8m(S8m v) { P_D(v.a); P_I(v.b); }
static void fill_S9(S9 *v, int s) { EACH(9) v->a[j] = (char)(s + j * 11); }
static void show_S9(S9 v) { EACH(9) P_I(v.a[j]); }
static void fill_S10(S10 *v, int s) { EACH(5) v->a[j] = (short)(s * 1000 - j); }
static void show_S10(S10 v) { EACH(5) P_I(v.a[j]); }
static void fill_S12f(S12f *v, int s) { v->a = s; v->b = s + 0.5f; v->c = -s; }
static void show_S12f(S12f v) { P_D(v.a); P_D(v.b); P_D(v.c); }
static void fill_S12m(S12m *v, int s) { v->a = s * 7; v->b = s / 8.0f; v->c = s * 3.0f; }
static void show_S12m(S12m v) { P_I(v.a); P_D(v.b); P_D(v.c); }
static void fill_S12n(S12n *v, int s) { v->a = s * 0.75f; v->b = s - 100; v->c = 1.0f / (s + 1); }
static void show_S12n(S12n v) { P_D(v.a); P_I(v.b); P_D(v.c); }
static void fill_S13(S13 *v, int s) { v->f = s * 2.5f; EACH(9) v->c[j] = (char)('a' + (s + j) % 26); }
static void show_S13(S13 v) { P_D(v.f); EACH(9) P_I(v.c[j]); }
static void fill_S15(S15 *v, int s) { EACH(15) v->a[j] = (char)(s * j - 50); }
static void show_S15(S15 v) { EACH(15) P_I(v.a[j]); }
static void fill_S16d(S16d *v, int s) { v->a = s / 3.0; v->b = -s * 1e100; }
static void show_S16d(S16d v) { P_D(v.a); P_D(v.b); }
static void fill_S16dl(S16dl *v, int s) { v->a = s + 0.1; v->b = -s * 1000000007L; }
static void show_S16dl(S16dl v) { P_D(v.a); P_I(v.b); }
static void fill_S16ld(S16ld *v, int s) { v->a = s * 123456789L; v->b = s - 0.3; }
static void show_S16ld(S16ld v) { P_I(v.a); P_D(v.b); }
static void fill_S16f4(S16f4 *v, int s) { EACH(4) v->a[j] = s * 0.5f + j; }
static void show_S16f4(S16f4 v) { EACH(4) P_D(v.a[j]); }
static void fill_S16x(S16x *v, int s) { v->x = s / 7.0L; }
static void show_S16x(S16x v) { P_L(v.x); }
static void fill_S16bf(S16bf *v, int s) { v->a = -s * 1000000000LL; v->b = (unsigned char)(s * 9); v->d = s * 0.0625; }
static void show_S16bf(S16bf v) { P_I(v.a); P_I(v.b); P_D(v.d); }
static void fill_Snest(Snest *v, int s) { v->p.x = s; v->p.y = -s * 0.5f; v->k = s * s; }
static void show_Snest(Snest v) { P_D(v.p.x); P_D(v.p.y); P_I(v.k); }
static void fill_SBF(SBF *v, int s) { v->a = (unsigned)s & 7; v->b = (unsigned)(s * 3) & 31; v->c = -s * 1000; }
static void show_SBF(SBF v) { P_I(v.a); P_I(v.b); P_I(v.c); }
static void fill_S20(S20 *v, int s) { EACH(5) v->a[j] = s * 10 + j; }
static void show_S20(S20 v) { EACH(5) P_I(v.a[j]); }
static void fill_S24(S24 *v, int s) { v->a = s; v->b = s * 0.1; v->c = -s; }
static void show_S24(S24 v) { P_D(v.a); P_D(v.b); P_D(v.c); }
static void fill_S24m(S24m *v, int s) { v->c = (char)(s + 'A'); v->d = s * 1.75; v->l = -s; }
static void show_S24m(S24m v) { P_I(v.c); P_D(v.d); P_I(v.l); }
static void fill_S32(S32 *v, int s) { EACH(4) v->a[j] = s * 1000000000000L + j; }
static void show_S32(S32 v) { EACH(4) P_I(v.a[j]); }
static void fill_S32x(S32x *v, int s) { v->x = -s / 3.0L; v->i = s * 17; }
static void show_S32x(S32x v) { P_L(v.x); P_I(v.i); }
static void fill_SUB(SUB *v, int s) { v->a = s * 0.375f; v->b = -s * 2.0f; }
static void show_SUB(SUB v) { P_D(v.a); P_D(v.b); }
static void fill_U8(U8 *v, int s) { v->d = s + 0.5; }
static void show_U8(U8 v) { P_D(v.d); }
static void fill_U8f(U8f *v, int s) { v->f[0] = s; v->f[1] = s * 2.0f; }
static void show_U8f(U8f v) { P_D(v.f[0]); P_D(v.f[1]); }
static void fill_U16(U16 *v, int s) { v->x = s * 1.0e300L * 1.0e300L; }
static void show_U16(U16 v) { P_L(v.x); }
static void fill_U12(U12 *v, int s) { EACH(12) v->c[j] = (char)(s + j); }
static void show_U12(U12 v) { EACH(12) P_I(v.c[j]); }

#define TYPES(X)                                                               \
    X(S1) X(S2) X(S3) X(S4f) X(S5) X(S6) X(S7) X(S8) X(S8f) X(S8m) X(S9)       \
    X(S10) X(S12f) X(S12m) X(S12n) X(S13) X(S15) X(S16d) X(S16dl) X(S16ld)     \
    X(S16f4) X(S16x) X(S16bf) X(Snest) X(SBF) X(S20) X(S24) X(S24m) X(S32)     \
    X(S32x) X(SUB) X(U8) X(U8f) X(U16) X(U12)

#define SHOW(T, tag, v)                                                        \
    do {                                                                       \
        printf("%s %s", tag, #T);                                              \
        show_##T(v);                                                           \
        printf("\n");                                                          \
    } while (0)

#define DECL(T)                                                                \
    T ret_##T(int s);                                                          \
    void take_##T(int k, T v, double d);                                       \
    T echo_##T(T a, long double x, T b);                                       \
    void many_##T(T a, T b, T c, T d, T e, T f, T g, T h, T i, int tail);      \
    T call_##T(T (*fn)(T, int), T v);
TYPES(DECL)

long double scal(int a, long double b, double c, float d, long e, long double f,
                 signed char g, unsigned long h, double i, double j, double k, double l,
                 double m, double n, double o, short p, float q);
float rf(float x, double y);
double rd(float x, long double y);
unsigned long d2ul(double d);
double ul2d(unsigned long u);
long double ul2ld(unsigned long u);
unsigned long ld2ul(long double x);
long double ld_cb(long double (*fn)(long double, int, double), long double x);

void lib_vshow(const char *fmt, ...);
void main_vshow(const char *fmt, ...);
void lib_vlist(const char *fmt, va_list ap);
void main_vlist(const char *fmt, va_list ap);
void lib_forward(const char *fmt, ...);
void lib_calls_main(void);

extern _Thread_local int lib_tls;
extern _Thread_local long main_tls;
int read_lib_tls(void);
long touch_main_tls(void);

/* i int, l long, u unsigned long, d double, L long double, p string; the
 * other letters are structures and unions. */
static void vdescribe(const char *who, const char *fmt, va_list ap)
{
    printf("%s:", who);
    for (const char *f = fmt; *f; f++) {
        switch (*f) {
        case 'i': P_I(va_arg(ap, int)); break;
        case 'l': P_I(va_arg(ap, long)); break;
        case 'u': P_U(va_arg(ap, unsigned long)); break;
        case 'd': P_D(va_arg(ap, double)); break;
        case 'L': P_L(va_arg(ap, long double)); break;
        case 'p': printf(" %s", va_arg(ap, const char *)); break;
        case 'a': show_S3(va_arg(ap, S3)); break;
        case 'b': show_S8f(va_arg(ap, S8f)); break;
        case 'c': show_S12m(va_arg(ap, S12m)); break;
        case 'e': show_S16dl(va_arg(ap, S16dl)); break;
        case 'f': show_S16ld(va_arg(ap, S16ld)); break;
        case 'g': show_S24(va_arg(ap, S24)); break;
        case 'h': show_S16x(va_arg(ap, S16x)); break;
        case 'k': show_U8(va_arg(ap, U8)); break;
        case 'm': show_S13(va_arg(ap, S13)); break;
        case 'n': show_S32x(va_arg(ap, S32x)); break;
        case 'o': show_Snest(va_arg(ap, Snest)); break;
        case 'q': show_S7(va_arg(ap, S7)); break;
        default: printf(" ?"); break;
        }
    }
    printf("\n");
}

/* The same variadic calls from either unit. */
static void do_vcalls(void (*fn)(const char *, ...))
{
    S3 a; S8f b; S12m c; S16dl e; S16ld f; S24 g; S16x h; U8 k; S13 m; S32x n; Snest o; S7 q;
    memset(&a, 0, sizeof a); fill_S3(&a, 1);
    memset(&b, 0, sizeof b); fill_S8f(&b, 2);
    memset(&c, 0, sizeof c); fill_S12m(&c, 3);
    memset(&e, 0, sizeof e); fill_S16dl(&e, 4);
    memset(&f, 0, sizeof f); fill_S16ld(&f, 5);
    memset(&g, 0, sizeof g); fill_S24(&g, 6);
    memset(&h, 0, sizeof h); fill_S16x(&h, 7);
    memset(&k, 0, sizeof k); fill_U8(&k, 8);
    memset(&m, 0, sizeof m); fill_S13(&m, 9);
    memset(&n, 0, sizeof n); fill_S32x(&n, 10);
    memset(&o, 0, sizeof o); fill_Snest(&o, 11);
    memset(&q, 0, sizeof q); fill_S7(&q, 12);
    fn("ildLpabcefghkmnoq", 1, 2L, 3.5, 4.25L, "five", a, b, c, e, f, g, h, k, m, n, o, q);
    fn("iiiiiiiidddddddddddLuLp", 1, 2, 3, 4, 5, 6, 7, 8, 0.5, 1.5, 2.5, 3.5, 4.5, 5.5, 6.5,
       7.5, 8.5, 9.5, 10.5, -1.0L / 3, 18446744073709551615UL, 1e-4000L, "end");
    fn("eeeeeeeeefffbbbbbbbbbccc", e, e, e, e, e, e, e, e, e, f, f, f, b, b, b, b, b, b, b, b, b,
       c, c, c);
    fn("");
}
SRC

cat > lib.c <<'SRC'
#include "t.h"

_Thread_local int lib_tls = 11;

#define LIB(T)                                                                 \
    T ret_##T(int s)                                                           \
    {                                                                          \
        T v;                                                                   \
        memset(&v, 0, sizeof v);                                               \
        fill_##T(&v, s);                                                       \
        return v;                                                              \
    }                                                                          \
    void take_##T(int k, T v, double d)                                        \
    {                                                                          \
        printf("take %d %a", k, d);                                            \
        show_##T(v);                                                           \
        printf("\n");                                                          \
    }                                                                          \
    T echo_##T(T a, long double x, T b)                                        \
    {                                                                          \
        printf("echo %La", x);                                                 \
        show_##T(a);                                                           \
        show_##T(b);                                                           \
        printf("\n");                                                          \
        return b;                                                              \
    }                                                                          \
    void many_##T(T a, T b, T c, T d, T e, T f, T g, T h, T i, int tail)       \
    {                                                                          \
        printf("many");                                                        \
        show_##T(a); show_##T(b); show_##T(c); show_##T(d); show_##T(e);       \
        show_##T(f); show_##T(g); show_##T(h); show_##T(i);                    \
        printf(" %d\n", tail);                                                 \
    }                                                                          \
    T call_##T(T (*fn)(T, int), T v)                                           \
    {                                                                          \
        T r = fn(v, 3);                                                        \
        SHOW(T, "call", r);                                                    \
        return r;                                                              \
    }
TYPES(LIB)

long double scal(int a, long double b, double c, float d, long e, long double f,
                 signed char g, unsigned long h, double i, double j, double k, double l,
                 double m, double n, double o, short p, float q)
{
    printf("scal %d %La %a %a %ld %La %d %lu %a %a %a %a %a %a %a %d %a\n", a, b, c, (double)d,
           e, f, g, h, i, j, k, l, m, n, o, p, (double)q);
    return b * 2 + f - c;
}

float rf(float x, double y) { return x * 2 + (float)y; }
double rd(float x, long double y) { return x + (double)y; }
unsigned long d2ul(double d) { return (unsigned long)d; }
double ul2d(unsigned long u) { return (double)u; }
long double ul2ld(unsigned long u) { return u; }
unsigned long ld2ul(long double x) { return (unsigned long)x; }

long double ld_cb(long double (*fn)(long double, int, double), long double x)
{
    long double r = fn(x, 2, 0.5);
    printf("ld_cb %La\n", r);
    return r * 3;
}

void lib_vshow(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vdescribe("lib", fmt, ap);
    va_end(ap);
}

void lib_vlist(const char *fmt, va_list ap)
{
    vdescribe("lib-list", fmt, ap);
}

void lib_forward(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    main_vlist(fmt, ap);
    va_end(ap);
}

void lib_calls_main(void)
{
    do_vcalls(main_vshow);
    main_vshow("Lhn", 0.75L, ret_S16x(3), ret_S32x(4));
}

int read_lib_tls(void)
{
    return lib_tls;
}

long touch_main_tls(void)
{
    main_tls += 100;
    return main_tls;
}
SRC

cat > main.c <<'SRC'
#include "t.h"

_Thread_local long main_tls = 22;

#define CB(T)                                                                  \
    static T cb_##T(T v, int k)                                                \
    {                                                                          \
        printf("cb %d", k);                                                    \
        show_##T(v);                                                           \
        printf("\n");                                                          \
        T r;                                                                   \
        memset(&r, 0, sizeof r);                                               \
        fill_##T(&r, 40 + k);                                                  \
        return r;                                                              \
    }
TYPES(CB)

#define USE(T)                                                                 \
    static void use_##T(void)                                                  \
    {                                                                          \
        T v, w, r, m[9];                                                       \
        memset(&v, 0, sizeof v);                                               \
        memset(&w, 0, sizeof w);                                               \
        fill_##T(&v, 1);                                                       \
        fill_##T(&w, 2);                                                       \
        take_##T(7, v, 0.5);                                                   \
        r = ret_##T(3);                                                        \
        SHOW(T, "ret", r);                                                     \
        r = echo_##T(v, 1.25L, w);                                             \
        SHOW(T, "echoed", r);                                                  \
        for (int j = 0; j < 9; j++) {                                          \
            memset(&m[j], 0, sizeof m[j]);                                     \
            fill_##T(&m[j], 10 + j);                                           \
        }                                                                      \
        many_##T(m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], 99);    \
        r = call_##T(cb_##T, v);                                               \
        SHOW(T, "called", r);                                                  \
    }
TYPES(USE)

void main_vshow(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vdescribe("main", fmt, ap);
    va_end(ap);
}

void main_vlist(const char *fmt, va_list ap)
{
    vdescribe("main-list", fmt, ap);
}

static void main_forward(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    lib_vlist(fmt, ap);
    va_end(ap);
}

static long double ld_twice(long double x, int k, double d)
{
    return x * k + d;
}

static int cmp_s16dl(const void *x, const void *y)
{
    const S16dl *a = x, *b = y;
    return (a->a > b->a) - (a->a < b->a);
}

#define RUN(T) use_##T();

int main(void)
{
    TYPES(RUN)

    long double s = scal(1, 2.5L, 3.25, 4.5f, -5, 1e-300L, -7, 18446744073709551615UL, 9, 10,
                         11, 12, 13, 14, 15, -16, 17.5f);
    printf("scal returned %La\n", s);
    printf("rf %a\n", (double)rf(1.5f, 0.25));
    printf("rd %a\n", rd(0.5f, 1.0L / 3));
    printf("d2ul %lu %lu %lu\n", d2ul(1e19), d2ul(9223372036854775808.0), d2ul(3.99));
    printf("ul2d %a %a %a\n", ul2d(18446744073709551615UL), ul2d(9223372036854777856UL),
           ul2d(12345));
    printf("ul2ld %La\n", ul2ld(18446744073709551615UL));
    printf("ld2ul %lu %lu\n", ld2ul(18446744073709551615.0L), ld2ul(1e19L));
    printf("ld_cb %La\n", ld_cb(ld_twice, 1.0L / 3));

    do_vcalls(lib_vshow);
    lib_calls_main();
    main_forward("dLiab", 1.5, 2.5L, 3, ret_S3(4), ret_S8f(5));
    lib_forward("Lfeq", -0.5L, ret_S16ld(6), ret_S16dl(7), ret_S7(8));

    S16dl arr[5];
    for (int j = 0; j < 5; j++) {
        memset(&arr[j], 0, sizeof arr[j]);
        arr[j].a = (j * 7 % 5) - 2.5;
        arr[j].b = j;
    }
    qsort(arr, 5, sizeof arr[0], cmp_s16dl);
    for (int j = 0; j < 5; j++)
        printf("sorted %ld %a\n", arr[j].b, arr[j].a);
    printf("glibc %Lf %.25Lg %Lf\n", strtold("2.5", NULL), 1.0L / 3, -1e30L);

    lib_tls += 5;
    int l = read_lib_tls();
    long t = touch_main_tls();
    printf("tls %d %ld %d %ld\n", l, t, lib_tls, main_tls);
    return 0;
}
SRC

"$REF" -std=c11 -O1 -w -c lib.c -o lib_ref.o || fail "$REF could not compile lib.c"
"$REF" -std=c11 -O1 -w -c main.c -o main_ref.o || fail "$REF could not compile main.c"
"$REF" main_ref.o lib_ref.o -o ref || fail "$REF could not link the reference program"
./ref > ref.out || fail "the reference program exited with $?"
[ -s ref.out ] || fail "the reference program printed nothing"

"$CINCEL" -c lib.c -o lib_cin.o || fail "cincel could not compile lib.c"
"$CINCEL" -c main.c -o main_cin.o || fail "cincel could not compile main.c"

for pair in "main_cin.o lib_ref.o" "main_ref.o lib_cin.o" "main_cin.o lib_cin.o"; do
    # shellcheck disable=SC2086
    "$CINCEL" $pair -o mixed || fail "cincel could not link $pair"
    ./mixed > mixed.out || fail "$pair exited with $?"
    if ! cmp -s ref.out mixed.out; then
        diff ref.out mixed.out | head -n 20 >&2
        fail "$pair prints something else than the reference"
    fi
done
exit 0
