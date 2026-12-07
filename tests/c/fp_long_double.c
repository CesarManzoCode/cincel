/* long double in the x87: 64-bit significand arithmetic, constants,
 * comparisons with NaN, conversions with every integer type (unsigned long
 * exact in both directions) and with float and double, truncation toward
 * zero without leaving the rounding mode changed, parameters and results
 * by memory and %st(0), and the glibc: printf with %Lf and strtold. */

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

/* The 10 bytes of the x87 format: significand, then sign and exponent. */
static unsigned long long mant(long double x)
{
    unsigned long long m;
    memcpy(&m, &x, 8);
    return m;
}

static unsigned sexp(long double x)
{
    unsigned short e;
    memcpy(&e, (char *)&x + 8, 2);
    return e;
}

static volatile long double lzero = 0.0L, lone = 1.0L, lthree = 3.0L;

static void arithmetic(void)
{
    long double a = lone, b = lthree;
    CHECK(a + b == 4.0L && a - b == -2.0L && b - a == 2.0L);
    CHECK(a * b == 3.0L && b / a == 3.0L);
    long double third = a / b;
    CHECK(mant(third) == 0xaaaaaaaaaaaaaaabull && sexp(third) == 0x3ffd);
    /* 64 significant bits: 1 + 2^-63 is distinct from 1 */
    long double tiny = 0x1p-63L;
    volatile long double vt = tiny;
    CHECK(lone + vt != lone);
    CHECK(lone + vt / 4 == lone);
    /* subtraction and division keep their operand order */
    volatile long double ten = 10.0L, four = 4.0L;
    CHECK(ten - four == 6.0L && four - ten == -6.0L);
    CHECK(ten / four == 2.5L && four / ten == 0.4L);
    long double acc = ten;
    acc -= 1;
    acc /= 3;
    acc *= -2;
    acc += 0.5L;
    CHECK(acc == -5.5L);
    /* round to nearest, ties to even, at 64 bits */
    volatile long double half_ulp = 0x1p-64L, three_quarters = 0x1.8p-64L;
    CHECK(lone + half_ulp == lone);
    CHECK(lone + three_quarters == 1.0L + 0x1p-63L);
}

static void constants_and_sign(void)
{
    long double c = 0.1L;
    CHECK(mant(c) == 0xcccccccccccccccdull && sexp(c) == 0x3ffb);
    long double z = lzero;
    long double nz = -z;
    CHECK(sexp(nz) == 0x8000 && mant(nz) == 0);
    CHECK(nz == z);
    CHECK(lone / nz < 0);
    long double inf = lone / z;
    CHECK(sexp(inf) == 0x7fff && mant(inf) == 0x8000000000000000ull);
    CHECK(sexp(-inf) == 0xffff);
    CHECK(-inf < -1e4000L);
    CHECK(sexp(-nz) == 0);
    long double big = 1e4000L;
    CHECK(big > (long double)1.7976931348623157e308);
    CHECK(sexp(0x1p-16445L) == 0 && mant(0x1p-16445L) == 1); /* smallest denormal */
}

static int cmp_mask(long double a, long double b)
{
    return (a == b) | (a != b) << 1 | (a < b) << 2 | (a <= b) << 3 | (a > b) << 4 |
           (a >= b) << 5;
}

static int cond_mask(long double a, long double b)
{
    int m = 0;
    if (a == b) m |= 1;
    if (a != b) m |= 2;
    if (a < b) m |= 4;
    if (a <= b) m |= 8;
    if (a > b) m |= 16;
    if (a >= b) m |= 32;
    return m;
}

static void comparisons(void)
{
    long double nan = lzero / lzero;
    CHECK(cmp_mask(nan, nan) == 2);
    CHECK(cmp_mask(nan, 1) == 2 && cmp_mask(1, nan) == 2);
    CHECK(cond_mask(nan, 0) == 2 && cond_mask(0, nan) == 2);
    CHECK(cmp_mask(1, 2) == (2 | 4 | 8));
    CHECK(cmp_mask(2, 1) == (2 | 16 | 32));
    CHECK(cmp_mask(2, 2) == (1 | 8 | 32));
    CHECK(cond_mask(1, 2) == (2 | 4 | 8));
    CHECK(cond_mask(-0.0L, 0.0L) == (1 | 8 | 32));
    CHECK((_Bool)nan == 1 && (_Bool)lzero == 0);
    CHECK(!nan == 0);
    long double l = 1.0L + 0x1p-63L;
    CHECK(l > 1.0L && (double)l == 1.0);
}

static void conversions(void)
{
    volatile long double x;
    x = -2.9L;
    CHECK((int)x == -2 && (long)x == -2 && (short)x == -2 && (signed char)x == -2);
    x = 2.9L;
    CHECK((int)x == 2 && (unsigned)x == 2 && (unsigned char)x == 2);
    x = 2147483647.0L;
    CHECK((int)x == INT_MAX);
    x = -2147483648.0L;
    CHECK((int)x == INT_MIN);
    x = 4294967295.0L;
    CHECK((unsigned)x == UINT_MAX);
    x = 9223372036854775807.0L; /* exact in 64 bits */
    CHECK((long)x == LONG_MAX);
    x = -9223372036854775808.0L;
    CHECK((long)x == LONG_MIN);
    x = 18446744073709551615.0L;
    CHECK((unsigned long)x == ULONG_MAX);
    x = 9223372036854775808.0L;
    CHECK((unsigned long)x == 9223372036854775808UL);
    x = 9223372036854775807.0L;
    CHECK((unsigned long)x == 9223372036854775807UL);
    x = 12345678901234567890.5L;
    CHECK((unsigned long)x == 12345678901234567890UL);
    x = 0.75L;
    CHECK((unsigned long)x == 0 && (long)x == 0);

    volatile unsigned long ul = ULONG_MAX;
    CHECK((long double)ul == 18446744073709551615.0L);
    ul = 0x8000000000000001UL;
    CHECK((long double)ul == 9223372036854775809.0L);
    ul = 7;
    CHECK((long double)ul == 7.0L);
    volatile long sl = LONG_MIN;
    CHECK((long double)sl == -9223372036854775808.0L);
    sl = LONG_MAX;
    CHECK((long double)sl == 9223372036854775807.0L);
    volatile unsigned u = UINT_MAX;
    CHECK((long double)u == 4294967295.0L);
    volatile int i = -5;
    CHECK((long double)i == -5.0L);
    volatile short s = -300;
    CHECK((long double)s == -300.0L);
    volatile unsigned char uc = 200;
    CHECK((long double)uc == 200.0L);

    volatile double d = 0.1;
    long double fromd = d;
    CHECK(mant(fromd) == 0xccccccccccccd000ull);
    volatile float f = 0.1f;
    long double fromf = f;
    CHECK((double)fromf == (double)0.1f);
    x = 0.1L;
    CHECK((double)x == 0.1);
    CHECK((float)x == 0.1f);
    x = 1e4000L;
    CHECK((double)x > 1.7976931348623157e308); /* infinity */
    x = lzero / lzero;
    double dn = (double)x;
    CHECK(dn != dn);

    /* the conversions above changed the rounding control only around
     * each fistp: arithmetic still rounds to nearest */
    volatile long double three_quarters = 0x1.8p-64L, quarter = 0x1p-66L;
    CHECK(lone + three_quarters == 1.0L + 0x1p-63L);
    CHECK(lone - quarter == lone);
}

static long double mix(int a, long double x, double y, float z, long double w, char c,
                       long double v)
{
    return a + x * 2 + y * 3 + z * 4 + w * 5 + c * 6 + v * 7;
}

static long double many(long double a, long double b, long double c, long double d,
                        long double e, long double f, long double g, long double h,
                        long double i, long double j)
{
    return a + b + c + d + e + f + g + h + i + j;
}

static long double many_mixed(int i1, double d1, long double l1, int i2, double d2, int i3,
                              double d3, int i4, double d4, int i5, double d5, int i6,
                              double d6, int i7, double d7, double d8, double d9,
                              long double l2, int i8)
{
    return i1 + d1 + l1 + i2 + d2 + i3 + d3 + i4 + d4 + i5 + d5 + i6 + d6 + i7 + d7 + d8 +
           d9 + l2 * 100 + i8 * 1000;
}

static long double no_value(int flag)
{
    if (flag)
        return 1.5L;
    return 2.5L;
}

static long double (*lp)(long double, long double, long double, long double, long double,
                         long double, long double, long double, long double, long double);

static int compare_ld(const void *a, const void *b)
{
    long double x = *(const long double *)a, y = *(const long double *)b;
    return (x > y) - (x < y);
}

static void calls(void)
{
    CHECK(mix(1, 2.0L, 3.0, 4.0f, 5.0L, 6, 7.0L) == 1 + 4 + 9 + 16 + 25 + 36 + 49);
    CHECK(many(1, 2, 3, 4, 5, 6, 7, 8, 9, 10) == 55);
    lp = many;
    CHECK(lp(1, 1, 1, 1, 1, 1, 1, 1, 1, 0x1p-58L) == 9 + 0x1p-58L);
    CHECK(lp(1, 1, 1, 1, 1, 1, 1, 1, 1, 0x1p-58L) != 9);
    CHECK(many_mixed(1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 3) ==
          17 + 200 + 3000);
    CHECK(no_value(1) == 1.5L && no_value(0) == 2.5L);
    no_value(1); /* the result in %st(0) is popped even when unused */
    no_value(0);
    CHECK(lone + 0x1p-63L != lone);

    char buf[128];
    snprintf(buf, sizeof buf, "%Lf %.3Lf %Lg", 1.5L, (long double)lthree / 4, 1e100L);
    CHECK(!strcmp(buf, "1.500000 0.750 1e+100"));
    snprintf(buf, sizeof buf, "%.20Lf", 1.0L + 0x1p-63L);
    CHECK(!strcmp(buf, "1.00000000000000000011"));
    snprintf(buf, sizeof buf, "%d %Lf %f %Lf %d", 1, 2.0L, 3.0, 4.0L, 5);
    CHECK(!strcmp(buf, "1 2.000000 3.000000 4.000000 5"));
    long double r = strtold("1.00000000000000000010842021724855044340074528008699", NULL);
    CHECK(r == 1.0L + 0x1p-63L);
    CHECK(strtold("-0x1.8p-1", NULL) == -0.75L);
    long double arr[6] = {3, -1, 2.5L, 1e30L, -1e-30L, 0};
    qsort(arr, 6, sizeof arr[0], compare_ld);
    CHECK(arr[0] == -1 && arr[1] == -1e-30L && arr[2] == 0 && arr[3] == 2.5L &&
          arr[4] == 3 && arr[5] == 1e30L);
}

int main(void)
{
    arithmetic();
    constants_and_sign();
    comparisons();
    conversions();
    calls();
    if (failures)
        printf("%d failures\n", failures);
    return failures != 0;
}
