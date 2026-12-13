/* float and double in SSE: arithmetic, constants, negation, comparisons
 * with NaN (every ordered comparison false, != true), infinities, the sign
 * of zero, and conversions with every integer type at the limits,
 * unsigned long in both directions included. Values come through volatile
 * objects so that nothing is folded at compile time. */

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

static unsigned long long dbits(double d)
{
    unsigned long long u;
    memcpy(&u, &d, sizeof u);
    return u;
}

static unsigned fbits(float f)
{
    unsigned u;
    memcpy(&u, &f, sizeof u);
    return u;
}

static double dfrom(unsigned long long u)
{
    double d;
    memcpy(&d, &u, sizeof d);
    return d;
}

static float ffrom(unsigned u)
{
    float f;
    memcpy(&f, &u, sizeof f);
    return f;
}

static volatile double vzero = 0.0, vone = 1.0, vtwo = 2.0, vthree = 3.0;
static volatile float fzero = 0.0f, fone = 1.0f, fthree = 3.0f;

static void arithmetic(void)
{
    double a = vone, b = vthree;
    CHECK(a + b == 4.0);
    CHECK(a - b == -2.0);
    CHECK(a * b == 3.0);
    CHECK(dbits(a / b) == 0x3fd5555555555555ull);
    float x = fone, y = fthree;
    CHECK(fbits(x / y) == 0x3eaaaaabu);
    CHECK(x + y == 4.0f && x - y == -2.0f && x * y == 3.0f);
    /* float arithmetic is done in float, not in double */
    float big = 16777216.0f;
    volatile float vbig = big;
    CHECK(vbig + fone == big);
    double third = 0.1 + 0.2;
    CHECK(dbits(third) == 0x3fd3333333333334ull);
    CHECK(1e308 * vtwo > 1e308);
    double compound = vtwo;
    compound *= 3.5;
    compound -= 1;
    compound /= 2;
    CHECK(compound == 3.0);
    float fc = fthree;
    fc += 0.5f;
    CHECK(fc == 3.5f);
}

static void constants(void)
{
    CHECK(dbits(0.1) == 0x3fb999999999999aull);
    CHECK(fbits(0.1f) == 0x3dcccccdu);
    CHECK(dbits(-0.0) == 0x8000000000000000ull);
    CHECK(fbits(-0.0f) == 0x80000000u);
    CHECK(dbits(0x1p-1074) == 1);
    CHECK(fbits(0x1p-149f) == 1);
    CHECK(dbits(1.7976931348623157e308) == 0x7fefffffffffffffull);
    CHECK(fbits(3.40282347e38f) == 0x7f7fffffu);
}

static void negation_and_zero(void)
{
    double z = vzero;
    double nz = -z;
    CHECK(dbits(nz) == 0x8000000000000000ull);
    CHECK(nz == z);          /* -0.0 == 0.0 */
    CHECK(!(nz < z) && !(nz > z));
    CHECK(vone / nz < 0 && vone / z > 0);
    CHECK(dbits(-nz) == 0);
    float fz = fzero;
    CHECK(fbits(-fz) == 0x80000000u);
    CHECK(fbits(-(-fz)) == 0);
    double inf = vone / z;
    CHECK(dbits(-inf) == 0xfff0000000000000ull);
    double nan = z / z;
    double negnan = -nan;
    CHECK((dbits(negnan) ^ dbits(nan)) == 0x8000000000000000ull);
    CHECK(z + nz == 0 && dbits(z + nz) == 0);
    CHECK(dbits(nz + nz) == 0x8000000000000000ull);
    CHECK(dbits(nz * vone) == 0x8000000000000000ull);
}

/* The six comparisons and their uses as conditions, both orders. */
static int cmp_mask(double a, double b)
{
    return (a == b) | (a != b) << 1 | (a < b) << 2 | (a <= b) << 3 | (a > b) << 4 |
           (a >= b) << 5;
}

static int cond_mask(double a, double b)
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

static int fcmp_mask(float a, float b)
{
    return (a == b) | (a != b) << 1 | (a < b) << 2 | (a <= b) << 3 | (a > b) << 4 |
           (a >= b) << 5;
}

static void comparisons(void)
{
    double nan = vzero / vzero;
    double inf = vone / vzero;
    CHECK(cmp_mask(nan, nan) == 2);
    CHECK(cmp_mask(nan, 1.0) == 2);
    CHECK(cmp_mask(1.0, nan) == 2);
    CHECK(cond_mask(nan, nan) == 2);
    CHECK(cond_mask(nan, 0.0) == 2);
    CHECK(cond_mask(0.0, nan) == 2);
    CHECK(cmp_mask(1.0, 2.0) == (2 | 4 | 8));
    CHECK(cmp_mask(2.0, 1.0) == (2 | 16 | 32));
    CHECK(cmp_mask(2.0, 2.0) == (1 | 8 | 32));
    CHECK(cond_mask(1.0, 2.0) == (2 | 4 | 8));
    CHECK(cond_mask(2.0, 2.0) == (1 | 8 | 32));
    CHECK(cmp_mask(inf, 1e308) == (2 | 16 | 32));
    CHECK(cmp_mask(-inf, inf) == (2 | 4 | 8));
    CHECK(cmp_mask(inf, inf) == (1 | 8 | 32));
    CHECK(cmp_mask(inf, nan) == 2);
    float fnan = fzero / fzero;
    CHECK(fcmp_mask(fnan, fnan) == 2);
    CHECK(fcmp_mask(fnan, 1.0f) == 2);
    CHECK(fcmp_mask(1.0f, 2.0f) == (2 | 4 | 8));
    CHECK(nan != nan);
    CHECK(!(nan == nan));
    CHECK(!nan == 0);          /* a NaN is true */
    CHECK((nan ? 1 : 0) == 1);
    CHECK((_Bool)nan == 1);
    CHECK((_Bool)vzero == 0);
    CHECK((_Bool)(-vzero) == 0);
    CHECK((vzero || nan) == 1);
    CHECK((vzero && 1) == 0);
    int loops = 0;
    for (double d = vzero; d < 3; d += 1)
        loops++;
    CHECK(loops == 3);
}

static void conversions_signed(void)
{
    volatile double d;
    d = 2147483647.0;
    CHECK((int)d == INT_MAX);
    d = -2147483648.0;
    CHECK((int)d == INT_MIN);
    d = -2.9;
    CHECK((int)d == -2 && (long)d == -2 && (short)d == -2 && (signed char)d == -2);
    d = 2.9;
    CHECK((int)d == 2 && (char)d == 2);
    d = 9223372036854774784.0; /* the largest double below 2^63 */
    CHECK((long)d == 9223372036854774784L);
    d = -9223372036854775808.0;
    CHECK((long)d == LONG_MIN);
    volatile float f = -16777216.0f;
    CHECK((int)f == -16777216);
    CHECK((long long)f == -16777216LL);
    volatile int i = INT_MIN;
    CHECK((double)i == -2147483648.0);
    i = INT_MAX;
    CHECK((float)i == 2147483648.0f);   /* rounds to nearest */
    volatile long l = LONG_MAX;
    CHECK((double)l == 9223372036854775808.0);
    l = LONG_MIN;
    CHECK((double)l == -9223372036854775808.0);
    l = (1L << 53) + 1;
    CHECK((double)l == 9007199254740992.0); /* ties to even */
    volatile short s = -32768;
    CHECK((double)s == -32768.0);
    volatile signed char c = -128;
    CHECK((float)c == -128.0f);
    volatile _Bool b = 1;
    CHECK((double)b == 1.0);
}

static void conversions_unsigned(void)
{
    volatile unsigned u = UINT_MAX;
    CHECK((double)u == 4294967295.0);
    CHECK((float)u == 4294967296.0f);
    volatile double d = 4294967295.0;
    CHECK((unsigned)d == UINT_MAX);
    d = 3000000000.0;
    CHECK((unsigned)d == 3000000000u);
    volatile unsigned long ul = ULONG_MAX;
    CHECK((double)ul == 18446744073709551616.0);
    CHECK((float)ul == 18446744073709551616.0f);
    ul = 1UL << 63;
    CHECK((double)ul == 9223372036854775808.0);
    ul = (1UL << 63) + 1;
    CHECK((double)ul == 9223372036854775808.0);
    ul = (1UL << 63) + 1025; /* above the halfway point: rounds up */
    CHECK((double)ul == 9223372036854777856.0);
    ul = 0x8000000000000400UL; /* exactly halfway: ties to even (down) */
    CHECK((double)ul == 9223372036854775808.0);
    ul = 0x8000000000000c00UL; /* halfway: ties to even (up) */
    CHECK((double)ul == 9223372036854779904.0);
    ul = 0x7fffffffffffffffUL;
    CHECK((double)ul == 9223372036854775808.0);
    ul = 12345;
    CHECK((double)ul == 12345.0 && (float)ul == 12345.0f);
    ul = 0;
    CHECK(dbits((double)ul) == 0);
    ul = 0xffffff8000000000UL; /* float: 24 bits, halfway case */
    CHECK((float)ul == 18446744073709551616.0f);
    ul = 0xffffff0000000000UL;
    CHECK(fbits((float)ul) == 0x5f7fffffu);

    d = 18446744073709549568.0; /* the largest double below 2^64 */
    CHECK((unsigned long)d == 18446744073709549568UL);
    d = 9223372036854775808.0;
    CHECK((unsigned long)d == 9223372036854775808UL);
    d = 9223372036854774784.0;
    CHECK((unsigned long)d == 9223372036854774784UL);
    d = 1e19;
    CHECK((unsigned long)d == 10000000000000000000UL);
    d = 0.99;
    CHECK((unsigned long)d == 0);
    d = 12.5;
    CHECK((unsigned long)d == 12 && (unsigned short)d == 12 && (unsigned char)d == 12);
    volatile float f = 18446742974197923840.0f; /* the largest float below 2^64 */
    CHECK((unsigned long)f == 18446742974197923840UL);
    f = 9223372036854775808.0f;
    CHECK((unsigned long)f == 9223372036854775808UL);
    f = 4294967040.0f;
    CHECK((unsigned)f == 4294967040u);
    volatile unsigned long long ull = ULLONG_MAX;
    CHECK((double)ull == 18446744073709551616.0);
}

static void float_double(void)
{
    volatile float f = 0.1f;
    double d = f;
    CHECK(dbits(d) == 0x3fb99999a0000000ull);
    volatile double dd = 0.1;
    float back = (float)dd;
    CHECK(fbits(back) == 0x3dcccccdu);
    dd = 1e300;
    CHECK(fbits((float)dd) == 0x7f800000u);
    dd = -1e300;
    CHECK(fbits((float)dd) == 0xff800000u);
    dd = 1e-300;
    CHECK(fbits((float)dd) == 0);
    dd = vzero / vzero;
    float fn = (float)dd;
    CHECK(fn != fn);
    f = ffrom(0x80000000u);
    CHECK(dbits((double)f) == 0x8000000000000000ull);
    f = ffrom(1); /* a denormal float is a normal double */
    CHECK((double)f == 0x1p-149);
    CHECK(dfrom(0x7ff0000000000000ull) == vone / vzero);
}

static double sum_doubles(double a, double b, double c, double d, double e, double f,
                          double g, double h, double i, double j, float k, int l)
{
    return a + b * 2 + c * 3 + d * 4 + e * 5 + f * 6 + g * 7 + h * 8 + i * 9 + j * 10 +
           k * 11 + l * 12;
}

static float pass_float(float a, int b, float c, double d)
{
    return a + (float)b + c + (float)d;
}

static double (*fp_ptr)(double, double, double, double, double, double, double, double,
                        double, double, float, int);

static void calls(void)
{
    double r = sum_doubles(1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1);
    CHECK(r == 78);
    fp_ptr = sum_doubles;
    CHECK(fp_ptr(1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0.5f, 2) == 1 + 10 + 5.5 + 24);
    CHECK(pass_float(1.5f, 2, 0.25f, 0.25) == 4.0f);
    CHECK(strtod("0x1.8p1", NULL) == 3.0);
    CHECK(atof("-2.5") == -2.5);
    char buf[64];
    snprintf(buf, sizeof buf, "%.3f %g %e", 3.14159, 0.5f, -1e10);
    CHECK(!strcmp(buf, "3.142 0.5 -1.000000e+10"));
    snprintf(buf, sizeof buf, "%f %f %f", vone / vzero, -vone / vzero, vone);
    CHECK(!strcmp(buf, "inf -inf 1.000000"));
}

int main(void)
{
    arithmetic();
    constants();
    negation_and_zero();
    comparisons();
    conversions_signed();
    conversions_unsigned();
    float_double();
    calls();
    if (failures)
        printf("%d failures\n", failures);
    return failures != 0;
}
