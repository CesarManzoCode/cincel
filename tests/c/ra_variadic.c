/* Register allocation under -O1 in variadic functions: a callee that keeps
 * many values live while va_arg walks the register save area and the
 * overflow area (integers, doubles, small and large structures, va_copy),
 * and callers that keep many values live across variadic calls, which
 * also set %al. Results are checked against the same values read from
 * arrays and against snprintf of arguments taken from memory. */

#include <stdarg.h>

int printf(const char *, ...);
int snprintf(char *, unsigned long, const char *, ...);
int strcmp(const char *, const char *);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

struct pair {
    long a;
    double b;
};

struct wide {
    long v[4];
};

/* n groups of (long, double, struct pair, struct wide), with twelve values
 * of its own live throughout. */
static double sum_groups(long seed, int n, ...)
{
    long k0 = seed + 1, k1 = seed * 3, k2 = seed ^ 77, k3 = seed - 5, k4 = seed * seed;
    long k5 = seed + 1000, k6 = seed * 7, k7 = seed | 3;
    double e0 = seed * 0.5, e1 = seed + 0.25, e2 = 1.5, e3 = -seed;
    va_list ap, copy;
    va_start(ap, n);
    va_copy(copy, ap);
    double s = 0;
    for (int i = 0; i < n; i++) {
        long l = va_arg(ap, long);
        double d = va_arg(ap, double);
        struct pair p = va_arg(ap, struct pair);
        struct wide w = va_arg(ap, struct wide);
        s += (double)l * (i + 1) + d + (double)p.a + p.b + (double)(w.v[0] - w.v[3]);
    }
    /* the copy walks the same arguments again */
    double again = 0;
    for (int i = 0; i < n; i++) {
        long l = va_arg(copy, long);
        double d = va_arg(copy, double);
        struct pair p = va_arg(copy, struct pair);
        struct wide w = va_arg(copy, struct wide);
        again += (double)l * (i + 1) + d + (double)p.a + p.b + (double)(w.v[0] - w.v[3]);
    }
    va_end(copy);
    va_end(ap);
    int ok = k0 == seed + 1 && k1 == seed * 3 && k2 == (seed ^ 77) && k3 == seed - 5 &&
             k4 == seed * seed && k5 == seed + 1000 && k6 == seed * 7 && k7 == (seed | 3) &&
             e0 == seed * 0.5 && e1 == seed + 0.25 && e2 == 1.5 && e3 == -seed && s == again;
    return ok ? s : -1e300;
}

static double sum_groups_ref(long *l, double *d, struct pair *p, struct wide *w, int n)
{
    double s = 0;
    for (int i = 0; i < n; i++)
        s += (double)l[i] * (i + 1) + d[i] + (double)p[i].a + p[i].b +
             (double)(w[i].v[0] - w[i].v[3]);
    return s;
}

static int call_groups(long x)
{
    long l[3] = {x, x * 2, -x};
    double d[3] = {x * 0.5, 2.25, -x * 0.125};
    struct pair p[3] = {{x + 1, 0.5}, {x - 1, -0.5}, {7, x * 0.25}};
    struct wide w[3] = {{{x, 1, 2, 3}}, {{4, 5, 6, x}}, {{x * x, 0, 0, 1}}};
    long live1 = x * 13, live2 = x + 99, live3 = ~x;
    double r = sum_groups(x, 3, l[0], d[0], p[0], w[0], l[1], d[1], p[1], w[1], l[2], d[2],
                          p[2], w[2]);
    return r == sum_groups_ref(l, d, p, w, 3) && live1 == x * 13 && live2 == x + 99 &&
           live3 == ~x;
}

/* Integers past the six registers and doubles past the eight. */
static long sum_ints(int n, ...)
{
    long a = n * 3L, b = n - 1L, c = n * n;
    va_list ap;
    va_start(ap, n);
    long s = 0;
    for (int i = 0; i < n; i++)
        s = s * 3 + va_arg(ap, int);
    va_end(ap);
    return s + a - 3L * n + b - (n - 1L) + c - (long)n * n;
}

static double sum_doubles(int n, ...)
{
    double a = n * 0.5, b = n + 0.75;
    va_list ap;
    va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i++)
        s = s * 0.5 + va_arg(ap, double);
    va_end(ap);
    return s + a - n * 0.5 + b - (n + 0.75);
}

/* A caller with many live values around snprintf, whose output must equal
 * that of arguments loaded from memory. */
static int format_live(int x)
{
    int a = x + 1, b = x * 2, c = x - 3, d = x ^ 9, e = x * x, f = -x;
    double g = x * 0.5, h = x + 0.125, i = x * 1.75, j = -x * 0.25;
    long k = (long)x * 100000, l = (long)x * x * x;
    char buf1[200], buf2[200];
    snprintf(buf1, sizeof buf1, "%d %d %d %d %d %d %.3f %.3f %.3f %.3f %ld %ld", a, b, c, d, e,
             f, g, h, i, j, k, l);
    volatile int vi[6] = {a, b, c, d, e, f};
    volatile double vd[4] = {g, h, i, j};
    volatile long vl[2] = {k, l};
    snprintf(buf2, sizeof buf2, "%d %d %d %d %d %d %.3f %.3f %.3f %.3f %ld %ld", vi[0], vi[1],
             vi[2], vi[3], vi[4], vi[5], vd[0], vd[1], vd[2], vd[3], vl[0], vl[1]);
    return !strcmp(buf1, buf2) && a == x + 1 && f == -x && g == x * 0.5 && l == (long)x * x * x;
}

int main(void)
{
    for (long x = -10; x <= 10; x++)
        CHECK(call_groups(x * 31));
    CHECK(sum_ints(0) == 0);
    CHECK(sum_ints(3, 1, 2, 3) == 1 * 9 + 2 * 3 + 3);
    CHECK(sum_ints(10, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1) == 29524);
    CHECK(sum_doubles(1, 2.0) == 2.0);
    CHECK(sum_doubles(10, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0) ==
          2.0 - 1.0 / 512);
    for (int x = -5; x <= 5; x++)
        CHECK(format_live(x * 17));
    return failures != 0;
}
