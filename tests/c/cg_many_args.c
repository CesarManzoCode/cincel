/* Calls with more than six integer arguments: the seventh and later go on
 * the stack in order, with an odd and an even number of them (the pad
 * that keeps %rsp aligned to 16); arguments of every width and sign are
 * widened as the ABI expects; the callee reads its stack parameters; and
 * the libc receives many variadic arguments. */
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

static long seven(long a, long b, long c, long d, long e, long f, long g)
{
    return a + 10 * b + 100 * c + 1000 * d + 10000 * e + 100000 * f + 1000000 * g;
}

static long eight(int a, int b, int c, int d, int e, int f, int g, int h)
{
    return (long)a - b + c - d + e - f + g * 1000L - h * 100000L;
}

static int mixed(signed char a, unsigned char b, short c, unsigned short d, int e, unsigned f,
                 long g, signed char h, unsigned char i, short j, unsigned short k)
{
    return a == -1 && b == 255 && c == -2 && d == 65535 && e == -3 && f == 4000000000u &&
           g == -5 && h == -128 && i == 128 && j == -32768 && k == 32768;
}

static unsigned long twelve(unsigned long a, unsigned long b, unsigned long c,
                            unsigned long d, unsigned long e, unsigned long f,
                            unsigned long g, unsigned long h, unsigned long i,
                            unsigned long j, unsigned long k, unsigned long l)
{
    unsigned long v[] = {a, b, c, d, e, f, g, h, i, j, k, l};
    unsigned long s = 0;
    for (int n = 0; n < 12; n++)
        s = s * 3 + v[n];
    return s;
}

static int sum_ptrs(int *a, int *b, int *c, int *d, int *e, int *f, int *g, int *h, int *i)
{
    return *a + *b + *c + *d + *e + *f + *g + *h + *i;
}

/* Calls a function of 7 arguments from a frame with an odd number of
 * 8-byte locals, so a missing pad would misalign the callee. */
static long nested(long x)
{
    long a = x, b = x + 1, c = x + 2;
    return seven(a, b, c, 0, 0, 0, seven(1, 0, 0, 0, 0, 0, 1));
}

int main(void)
{
    CHECK(seven(1, 2, 3, 4, 5, 6, 7) == 7654321);
    CHECK(eight(1, 2, 3, 4, 5, 6, 7, 8) == 1 - 2 + 3 - 4 + 5 - 6 + 7000 - 800000L);
    CHECK(mixed(-1, 255, -2, 65535, -3, 4000000000u, -5, -128, 128, -32768, 32768));
    unsigned long t = twelve(1, 2, 0, 1, 2, 0, 1, 2, 0, 1, 2, 0);
    unsigned long want = 0;
    for (int n = 0; n < 12; n++)
        want = want * 3 + (unsigned long)(n % 3 == 0 ? 1 : n % 3 == 1 ? 2 : 0);
    CHECK(t == want);
    int v[9] = {1, 2, 3, 4, 5, 6, 7, 8, 9};
    CHECK(sum_ptrs(&v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8]) == 45);
    CHECK(nested(1) == 1 + 20 + 300 + 1000000L * 1000001);
    char buf[128];
    int n = snprintf(buf, sizeof buf, "%d %d %d %d %d %d %d %d %d %ld %s", 1, 2, 3, 4, 5, 6, 7,
                     8, 9, 10L, "x");
    CHECK(n == 22);
    CHECK(strcmp(buf, "1 2 3 4 5 6 7 8 9 10 x") == 0);
    printf("%s|%d|%u|%ld|%c|%x|%lu|%d|%s\n", "a", -1, 4000000000u, -9L, 'q', 255, 18446744073709551615UL,
           7, "z");
    return failures != 0;
}
