/* Variadic functions defined here: va_start after named parameters of
 * every class (so the register save area starts at the right offsets),
 * va_arg of integers, pointers, doubles and long double past the
 * registers into the overflow area, of structures and unions of every
 * classification (INTEGER, SSE, mixed, MEMORY, X87), va_copy, a va_list
 * passed to another function and to vsnprintf, and a hidden result
 * pointer before the named parameters. */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

struct ii { int a, b; };                   /* INTEGER */
struct ff { float x, y; };                 /* SSE */
struct dl { double d; long l; };           /* SSE, INTEGER */
struct ld { long l; double d; };           /* INTEGER, SSE */
struct fff { float x, y, z; };             /* SSE, SSE */
struct c3 { char c[3]; };                  /* INTEGER, 3 bytes */
struct big { long v[4]; };                 /* MEMORY */
struct lds { long double x; };             /* X87: memory as an argument */
union uf { float f; int i; };              /* INTEGER */
struct dd { double a, b; };                /* SSE, SSE */

static long sum_ints(int n, ...)
{
    va_list ap;
    va_start(ap, n);
    long s = 0;
    for (int i = 0; i < n; i++)
        s += va_arg(ap, int);
    va_end(ap);
    return s;
}

static double sum_doubles(int n, ...)
{
    va_list ap;
    va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i++)
        s += va_arg(ap, double) * (i + 1);
    va_end(ap);
    return s;
}

/* Named parameters take 3 general and 2 vector registers. */
static double after_named(int a, double b, long c, double d, char *e, ...)
{
    va_list ap;
    va_start(ap, e);
    double s = a + b + c + d + (double)strlen(e);
    long i1 = va_arg(ap, long);
    double d1 = va_arg(ap, double);
    int i2 = va_arg(ap, int);
    long double l1 = va_arg(ap, long double);
    double d2 = va_arg(ap, double);
    char *p = va_arg(ap, char *);
    long i3 = va_arg(ap, long);
    long i4 = va_arg(ap, long);
    double d3 = va_arg(ap, double);
    va_end(ap);
    return s + i1 + d1 + i2 + (double)l1 + d2 + (double)strlen(p) + i3 + i4 + d3;
}

/* A format of type letters: i int, l long, d double, L long double,
 * p string, and one letter per structure type. */
static void describe(char *out, size_t size, const char *fmt, va_list ap)
{
    size_t used = 0;
    out[0] = 0;
    for (const char *f = fmt; *f; f++) {
        char item[96];
        switch (*f) {
        case 'i': snprintf(item, sizeof item, "%d ", va_arg(ap, int)); break;
        case 'l': snprintf(item, sizeof item, "%ld ", va_arg(ap, long)); break;
        case 'd': snprintf(item, sizeof item, "%g ", va_arg(ap, double)); break;
        case 'L': snprintf(item, sizeof item, "%Lg ", va_arg(ap, long double)); break;
        case 'p': snprintf(item, sizeof item, "%s ", va_arg(ap, char *)); break;
        case 'A': {
            struct ii v = va_arg(ap, struct ii);
            snprintf(item, sizeof item, "ii{%d,%d} ", v.a, v.b);
            break;
        }
        case 'B': {
            struct ff v = va_arg(ap, struct ff);
            snprintf(item, sizeof item, "ff{%g,%g} ", v.x, v.y);
            break;
        }
        case 'C': {
            struct dl v = va_arg(ap, struct dl);
            snprintf(item, sizeof item, "dl{%g,%ld} ", v.d, v.l);
            break;
        }
        case 'D': {
            struct ld v = va_arg(ap, struct ld);
            snprintf(item, sizeof item, "ld{%ld,%g} ", v.l, v.d);
            break;
        }
        case 'E': {
            struct fff v = va_arg(ap, struct fff);
            snprintf(item, sizeof item, "fff{%g,%g,%g} ", v.x, v.y, v.z);
            break;
        }
        case 'F': {
            struct c3 v = va_arg(ap, struct c3);
            snprintf(item, sizeof item, "c3{%c%c%c} ", v.c[0], v.c[1], v.c[2]);
            break;
        }
        case 'G': {
            struct big v = va_arg(ap, struct big);
            snprintf(item, sizeof item, "big{%ld,%ld,%ld,%ld} ", v.v[0], v.v[1], v.v[2], v.v[3]);
            break;
        }
        case 'H': {
            struct lds v = va_arg(ap, struct lds);
            snprintf(item, sizeof item, "lds{%Lg} ", v.x);
            break;
        }
        case 'U': {
            union uf v = va_arg(ap, union uf);
            snprintf(item, sizeof item, "uf{%d} ", v.i);
            break;
        }
        case 'K': {
            struct dd v = va_arg(ap, struct dd);
            snprintf(item, sizeof item, "dd{%g,%g} ", v.a, v.b);
            break;
        }
        default: snprintf(item, sizeof item, "? "); break;
        }
        size_t n = strlen(item);
        if (used + n < size) {
            memcpy(out + used, item, n + 1);
            used += n;
        }
    }
}

static char text[1024];

static void show(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    describe(text, sizeof text, fmt, ap);
    va_end(ap);
}

/* Twice over the same arguments through va_copy. */
static char first[512], second[512];

static void twice(const char *fmt, ...)
{
    va_list ap, again;
    va_start(ap, fmt);
    va_copy(again, ap);
    describe(first, sizeof first, fmt, ap);
    describe(second, sizeof second, fmt, again);
    va_end(again);
    va_end(ap);
}

/* A large result: the hidden pointer comes before the named parameter. */
static struct big make_big(int n, ...)
{
    va_list ap;
    va_start(ap, n);
    struct big b = {{0, 0, 0, 0}};
    for (int i = 0; i < n && i < 4; i++)
        b.v[i] = va_arg(ap, long);
    va_end(ap);
    return b;
}

/* A va_list taken halfway by another function. */
static int take_two(va_list *ap)
{
    int a = va_arg(*ap, int);
    int b = va_arg(*ap, int);
    return a * 10 + b;
}

static int halves(int n, ...)
{
    va_list ap;
    va_start(ap, n);
    int x = take_two(&ap);
    int y = take_two(&ap);
    va_end(ap);
    return x * 100 + y;
}

static int my_snprintf(char *buf, size_t size, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(buf, size, fmt, ap);
    va_end(ap);
    return r;
}

/* Only named arguments: va_start with nothing after them. */
static int none(int a, ...)
{
    va_list ap;
    va_start(ap, a);
    va_end(ap);
    return a;
}

/* Floating named parameters past the eight vector registers. */
static double past_sse(double a, double b, double c, double d, double e, double f, double g,
                       double h, double i, ...)
{
    va_list ap;
    va_start(ap, i);
    double x = va_arg(ap, double);
    int k = va_arg(ap, int);
    va_end(ap);
    return a + b + c + d + e + f + g + h + i + x + k;
}

int main(void)
{
    CHECK(sum_ints(0) == 0);
    CHECK(sum_ints(3, 1, 2, 3) == 6);
    CHECK(sum_ints(10, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10) == 55);
    CHECK(sum_doubles(2, 1.0, 2.0) == 5.0);
    CHECK(sum_doubles(10, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0) == 55.0);
    CHECK(sum_doubles(1, 2.5f) == 2.5); /* float promoted to double */

    double r = after_named(1, 2.0, 3, 4.0, "five", 6L, 7.0, 8, 9.0L, 10.0, "eleven......", 12L,
                           13L, 14.0);
    CHECK(r == 1 + 2 + 3 + 4 + 4 + 6 + 7 + 8 + 9 + 10 + 12 + 12 + 13 + 14);

    struct ii a = {1, -2};
    struct ff b = {1.5f, -2.5f};
    struct dl c = {3.25, 4};
    struct ld d = {5, 6.75};
    struct fff e = {0.5f, 1.5f, 2.5f};
    struct c3 f = {{'x', 'y', 'z'}};
    struct big g = {{7, 8, 9, 10}};
    struct lds h = {1.25L};
    union uf u;
    u.i = 77;
    struct dd k = {8.5, -9.5};

    show("iAiBdCDEFGHUK", 1, a, 2, b, 3.0, c, d, e, f, g, h, u, k);
    CHECK(!strcmp(text, "1 ii{1,-2} 2 ff{1.5,-2.5} 3 dl{3.25,4} ld{5,6.75} "
                        "fff{0.5,1.5,2.5} c3{xyz} big{7,8,9,10} lds{1.25} uf{77} dd{8.5,-9.5} "));
    /* enough of each to run out of registers partway through */
    show("CCCCCDDDKKKKKKiLdd", c, c, c, c, c, d, d, d, k, k, k, k, k, k, 42, 3.5L, 1.0, 2.0);
    CHECK(!strcmp(text, "dl{3.25,4} dl{3.25,4} dl{3.25,4} dl{3.25,4} dl{3.25,4} ld{5,6.75} "
                        "ld{5,6.75} ld{5,6.75} dd{8.5,-9.5} dd{8.5,-9.5} dd{8.5,-9.5} "
                        "dd{8.5,-9.5} dd{8.5,-9.5} dd{8.5,-9.5} 42 3.5 1 2 "));
    show("llllllAlFBdddddddddEp", 1L, 2L, 3L, 4L, 5L, 6L, a, 7L, f, b, 1.0, 2.0, 3.0, 4.0, 5.0,
         6.0, 7.0, 8.0, 9.0, e, "end");
    CHECK(!strcmp(text, "1 2 3 4 5 6 ii{1,-2} 7 c3{xyz} ff{1.5,-2.5} 1 2 3 4 5 6 7 8 9 "
                        "fff{0.5,1.5,2.5} end "));
    show("LiLiL", 1.5L, 2, -2.5L, 3, 1e300L);
    CHECK(!strcmp(text, "1.5 2 -2.5 3 1e+300 "));

    twice("idLAK", 5, 6.5, 7.5L, a, k);
    CHECK(!strcmp(first, "5 6.5 7.5 ii{1,-2} dd{8.5,-9.5} "));
    CHECK(!strcmp(first, second));

    struct big mb = make_big(4, 11L, 12L, 13L, 14L);
    CHECK(mb.v[0] == 11 && mb.v[1] == 12 && mb.v[2] == 13 && mb.v[3] == 14);
    CHECK(halves(4, 1, 2, 3, 4) == 1234);

    char buf[64];
    CHECK(my_snprintf(buf, sizeof buf, "%d|%s|%.2f|%Lg|%c", -3, "ab", 2.125, 0.5L, 'q') == 16);
    CHECK(!strcmp(buf, "-3|ab|2.12|0.5|q"));
    CHECK(none(9) == 9 && none(8, 1.0, 2) == 8);
    CHECK(past_sse(1, 2, 3, 4, 5, 6, 7, 8, 9, 10.0, 11) == 66);

    if (failures)
        printf("%d failures\n", failures);
    return failures != 0;
}
