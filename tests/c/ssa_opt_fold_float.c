/* Floating folding of the -O1 optimizer (SCCP): NaN in folded
 * comparisons (unordered: only != is true) and in branches, negative zero
 * kept apart from positive zero (sign seen through 1/x), rounding of each
 * operation to the precision of its type, conversions between integers
 * and floating types with rounding and truncation toward zero, and the
 * long double extended precision. Values go through local variables so
 * that the SSA passes fold them; volatile copies redo the work at run
 * time. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static int nan_compares(void)
{
    double zero = 0.0;
    double n = zero / zero;
    CHECK(n != n);
    CHECK(!(n == n));
    CHECK(!(n < 1.0));
    CHECK(!(n > 1.0));
    CHECK(!(n <= n));
    CHECK(!(n >= 0.0));
    int taken = 0;
    if (n == n)
        taken = 1;
    CHECK(taken == 0);
    if (n < 0.0 || n > 0.0 || n == 0.0)
        taken = 2;
    CHECK(taken == 0);
    float fz = 0.0f;
    float fn = fz / fz;
    CHECK(fn != fn);
    CHECK(!(fn == fn));
    long double lz = 0.0L;
    long double ln = lz / lz;
    CHECK(ln != ln);
    /* a NaN is true as a condition */
    CHECK(n ? 1 : 0);
    volatile double vn = n;
    CHECK(vn != vn);
    return 1;
}

static int negative_zero(void)
{
    double pz = 0.0;
    double nz = -pz;
    CHECK(nz == pz);
    CHECK(1.0 / nz < 0);
    CHECK(1.0 / pz > 0);
    double sum = nz + pz;
    CHECK(1.0 / sum > 0);
    double prod = pz * -1.0;
    CHECK(1.0 / prod < 0);
    double diff = pz - pz;
    CHECK(1.0 / diff > 0);
    double nn = nz - pz;
    CHECK(1.0 / nn < 0);
    float fnz = -0.0f;
    CHECK(1.0f / fnz < 0);
    long double lnz = -0.0L;
    CHECK(1.0L / lnz < 0);
    /* a negative zero is false as a condition */
    CHECK(!(nz ? 1 : 0));
    double a = __builtin_fabs(nz);
    CHECK(1.0 / a > 0);
    /* -0.0 and 0.0 are distinct constants in a phi node */
    double sel = pz;
    if (pz == 0.0)
        sel = nz;
    CHECK(1.0 / sel < 0);
    return 1;
}

static int rounding(void)
{
    float third = 1.0f;
    third = third / 3.0f;
    volatile float vthird = 1.0f;
    CHECK(third == vthird / 3.0f);
    double big = 9007199254740992.0;
    double bump = big + 1.0;
    CHECK(bump == big);
    float f16 = 16777216.0f;
    CHECK(f16 + 1.0f == f16);
    long double lbig = 9007199254740992.0L;
    CHECK(lbig + 1.0L != lbig);
    double tenth = 0.1;
    float ft = (float)tenth;
    volatile double vtenth = 0.1;
    CHECK(ft == (float)vtenth);
    CHECK((double)ft != tenth);
    double inf = 1e308;
    inf = inf * 10.0;
    CHECK(inf > 1e308 && inf - inf != inf - inf);
    return 1;
}

static int conversions(void)
{
    double d = 3.99;
    CHECK((int)d == 3);
    double nd = -3.99;
    CHECK((int)nd == -3);
    double u = 4e9;
    CHECK((unsigned)u == 4000000000u);
    long l = 16777217;
    CHECK((float)l == 16777216.0f);
    long long ll = 9007199254740993LL;
    CHECK((double)ll == 9007199254740992.0);
    unsigned long long ull = 18446744073709551615ull;
    CHECK((double)ull == 18446744073709551616.0);
    unsigned ui = 4294967295u;
    CHECK((double)ui == 4294967295.0);
    int mi = -1;
    CHECK((double)mi == -1.0);
    float f = 2.5f;
    CHECK((long)f == 2);
    double neg = -0.5;
    CHECK((int)neg == 0);
    long double ld = 1.0L / 3.0L;
    double dd = (double)ld;
    volatile long double vld = 1.0L;
    CHECK(dd == (double)(vld / 3.0L));
    double tl = 1e19;
    CHECK((unsigned long)tl == 10000000000000000000ul);
    volatile double vd = 3.99;
    CHECK((int)vd == (int)d);
    return 1;
}

int main(void)
{
    nan_compares();
    negative_zero();
    rounding();
    conversions();
    return failures != 0;
}
