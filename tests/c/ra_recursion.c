/* Register allocation under -O1 and the callee-saved registers: recursive
 * and mutually recursive functions that keep more values across the call
 * than there are callee-saved registers and check them when it returns,
 * comparison functions called by the libc's qsort and bsearch (compiled by
 * another compiler, which relies on %rbx, %rbp and %r12-%r15 surviving),
 * and recursion through functions with variable-length arrays and alloca,
 * whose returns must restore %rsp before popping the saved registers. */

#include <stdlib.h>

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

/* Eight integers and two doubles live across the recursive call. */
static long deep(int n, long x)
{
    if (n == 0)
        return x;
    long a = x + n, b = x * 3, c = x ^ n, d = x - 7, e = n * 11L, f = x | 1, g = x & 0xff;
    long h = x * n;
    double p = x * 0.5, q = n + 0.25;
    long r = deep(n - 1, x + 1);
    int ok = a == x + n && b == x * 3 && c == (x ^ n) && d == x - 7 && e == n * 11L &&
             f == (x | 1) && g == (x & 0xff) && h == x * n && p == x * 0.5 && q == n + 0.25;
    return ok ? r + a - b + c - d + e - f + g - h : -1000000000L;
}

static long deep_ref(int n, long x)
{
    long r = x + n;
    for (int k = n; k > 0; k--) {
        long y = x + (n - k);
        r += (y + k) - y * 3 + (y ^ k) - (y - 7) + k * 11L - (y | 1) + (y & 0xff) - y * k;
    }
    return r;
}

static int is_odd(unsigned n, unsigned long *trail);

static int is_even(unsigned n, unsigned long *trail)
{
    unsigned long keep = *trail * 3 + n;
    if (n == 0)
        return 1;
    int r = is_odd(n - 1, trail);
    *trail += keep - *trail * 3;
    return r;
}

static int is_odd(unsigned n, unsigned long *trail)
{
    unsigned long keep = *trail + n * 5ul;
    if (n == 0)
        return 0;
    int r = is_even(n - 1, trail);
    *trail ^= keep;
    return r;
}

static int calls;

/* Many temporaries in a function that libc calls back. */
static int compare_ints(const void *pa, const void *pb)
{
    int a = *(const int *)pa, b = *(const int *)pb;
    int a1 = a * 3, a2 = a ^ 0x5555, a3 = a + 17, a4 = a - 99;
    int b1 = b * 3, b2 = b ^ 0x5555, b3 = b + 17, b4 = b - 99;
    calls++;
    /* lhs == a and rhs == b, through every temporary */
    int lhs = a1 - (a1 - a) + a3 - a4 - 116 + (a2 ^ 0x5555) - a;
    int rhs = b1 - (b1 - b) + b3 - b4 - 116 + (b2 ^ 0x5555) - b;
    return (lhs > rhs) - (lhs < rhs);
}

static int sorted_ok(void)
{
    int v[200];
    unsigned s = 12345;
    for (int i = 0; i < 200; i++) {
        s = s * 1103515245u + 12345u;
        v[i] = (int)(s >> 8) % 100000 - 50000;
    }
    long keep1 = 11, keep2 = 22, keep3 = 33, keep4 = 44, keep5 = 55, keep6 = 66;
    qsort(v, 200, sizeof v[0], compare_ints);
    for (int i = 1; i < 200; i++)
        if (v[i - 1] > v[i])
            return 0;
    for (int i = 0; i < 200; i += 13) {
        int *found = bsearch(&v[i], v, 200, sizeof v[0], compare_ints);
        if (!found || *found != v[i])
            return 0;
    }
    return keep1 + keep2 + keep3 + keep4 + keep5 + keep6 == 231;
}

/* A variable-length array in each frame, sized by the depth. */
static long vla_rec(int n, long x)
{
    if (n == 0)
        return x;
    long k1 = x + 1, k2 = x * 2, k3 = x + n, k4 = x - n, k5 = x * n, k6 = n;
    long a[n + 1];
    for (int i = 0; i <= n; i++)
        a[i] = x + i;
    long r = vla_rec(n - 1, x + 1);
    long s = 0;
    for (int i = 0; i <= n; i++)
        s += a[i];
    if (k1 != x + 1 || k2 != x * 2 || k3 != x + n || k4 != x - n || k5 != x * n || k6 != n)
        return -1000000000L;
    return r + s;
}

static long vla_rec_ref(int n, long x)
{
    long r = x + n;
    for (int k = n; k > 0; k--) {
        long y = x + (n - k);
        r += (k + 1) * y + (long)k * (k + 1) / 2;
    }
    return r;
}

/* alloca in a loop, with values live across the calls that fill it. */
static int fill(char *p, int n, int c)
{
    for (int i = 0; i < n; i++)
        p[i] = (char)(c + i);
    return n;
}

static long alloca_rec(int n)
{
    if (n == 0)
        return 0;
    long k1 = n * 3L, k2 = n * 5L, k3 = n * 7L, k4 = n * 9L, k5 = n * 11L, k6 = n * 13L;
    long s = 0;
    for (int j = 1; j <= 3; j++) {
        char *p = __builtin_alloca((unsigned long)(n * j));
        s += fill(p, n * j, j);
        s += p[n * j - 1];
    }
    long r = alloca_rec(n - 1);
    if (k1 != n * 3L || k2 != n * 5L || k3 != n * 7L || k4 != n * 9L || k5 != n * 11L ||
        k6 != n * 13L)
        return -1000000000L;
    return r + s;
}

static long alloca_rec_ref(int n)
{
    long r = 0;
    for (int m = 1; m <= n; m++)
        for (int j = 1; j <= 3; j++)
            r += m * j + (j + m * j - 1);
    return r;
}

int main(void)
{
    CHECK(deep(0, 5) == 5);
    CHECK(deep(1, 5) == deep_ref(1, 5));
    CHECK(deep(50, 1000) == deep_ref(50, 1000));
    CHECK(deep(3000, -77) == deep_ref(3000, -77));
    unsigned long t1 = 1, t2 = 1;
    CHECK(is_even(100, &t1) == 1);
    CHECK(is_odd(77, &t2) == 1);
    CHECK(sorted_ok());
    CHECK(calls > 0);
    CHECK(vla_rec(0, 9) == 9);
    CHECK(vla_rec(20, 3) == vla_rec_ref(20, 3));
    CHECK(vla_rec(200, -50) == vla_rec_ref(200, -50));
    CHECK(alloca_rec(1) == alloca_rec_ref(1));
    CHECK(alloca_rec(40) == alloca_rec_ref(40));
    return failures != 0;
}
