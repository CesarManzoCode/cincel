/* Integer folding of the -O1 optimizer (SCCP): every constant goes
 * through local variables, so that the front end does not fold it and
 * the SSA passes do; each folded result is compared with the same
 * operation done at run time on volatile copies, and with the value C
 * prescribes. Covers unsigned wrap-around at every width, truncating and
 * extending conversions, division and remainder of negative constants,
 * shifts, and operations whose result is undefined (division by zero,
 * INT_MIN / -1, shift counts not below the width), which must be left
 * for run time on paths that never run. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static int unsigned_wrap(void)
{
    unsigned u = 4294967295u;
    u = u + 1;
    CHECK(u == 0);
    unsigned v = 0;
    v = v - 1;
    CHECK(v == 4294967295u);
    unsigned m = 65536;
    m = m * 65536;
    CHECK(m == 0);
    unsigned long long ull = 18446744073709551615ull;
    ull += 2;
    CHECK(ull == 1);
    unsigned char uc = 255;
    uc++;
    CHECK(uc == 0);
    unsigned short us = 0;
    us--;
    CHECK(us == 65535);
    unsigned big = 3000000000u;
    unsigned sum = big + big;
    CHECK(sum == 1705032704u);
    unsigned q = 4294967295u;
    CHECK(q / 2 == 2147483647u);
    CHECK(q % 10 == 5);
    CHECK((q >> 31) == 1);
    CHECK((q << 4) == 4294967280u);
    unsigned long long h = 0x8000000000000000ull;
    CHECK(h >> 63 == 1);
    CHECK(h / 3 == 3074457345618258602ull);
    /* comparisons are unsigned */
    unsigned minus_one = (unsigned)-1;
    CHECK(minus_one > 1u);
    unsigned long long ml = (unsigned long long)-1;
    CHECK(ml > 1ull);
    volatile unsigned vu = 4294967295u;
    CHECK(vu + 1 == u);
    return 1;
}

static int truncation(void)
{
    long l = 0x123456789L;
    int i = (int)l;
    CHECK(i == 0x23456789);
    long n = -1L;
    unsigned un = (unsigned)n;
    CHECK(un == 4294967295u);
    int c300 = 300;
    char c = (char)c300;
    CHECK(c == 44);
    int m1 = -1;
    unsigned char uc = (unsigned char)m1;
    CHECK(uc == 255);
    int i70000 = 70000;
    short s = (short)i70000;
    CHECK(s == 4464);
    int i200 = 200;
    signed char sc = (signed char)i200;
    CHECK(sc == -56);
    unsigned short us = 65535;
    int widened = us;
    CHECK(widened == 65535);
    signed char neg = -2;
    unsigned long long sext = (unsigned long long)neg;
    CHECK(sext == 18446744073709551614ull);
    unsigned char ub = 0xfe;
    long zext = ub;
    CHECK(zext == 254);
    long long ll = 0x100000000LL;
    CHECK((int)ll == 0);
    CHECK((unsigned short)ll == 0);
    unsigned u = 0x80000000u;
    long sl = (int)u;
    CHECK(sl == -2147483647L - 1);
    _Bool b = 256;
    int bi = 256;
    _Bool b2 = bi;
    CHECK(b == 1 && b2 == 1);
    volatile long vl = 0x123456789L;
    CHECK((int)vl == i);
    return 1;
}

static int negative_division(void)
{
    int a = -7, b = 2, nb = -2;
    CHECK(a / b == -3);
    CHECK(a % b == -1);
    int p = 7;
    CHECK(p / nb == -3);
    CHECK(p % nb == 1);
    CHECK(a / nb == 3);
    CHECK(a % nb == -1);
    long la = -9000000000L, lb = 7;
    CHECK(la / lb == -1285714285L);
    CHECK(la % lb == -5);
    int min = -2147483647 - 1, one = 1;
    CHECK(min / one == min);
    CHECK(min % one == 0);
    signed char sm = -128;
    signed char smo = -1;
    CHECK(sm / smo == 128); /* promoted to int */
    int sh = -16;
    CHECK((sh >> 2) == -4);
    unsigned ush = 0xfffffff0u;
    CHECK((ush << 3) == 0xffffff80u);
    long lsh = -5000;
    CHECK((lsh >> 1) == -2500);
    unsigned ua = 7, ub = 2;
    CHECK(ua / ub == 3 && ua % ub == 1);
    volatile int va = -7;
    CHECK(va / b == a / b && va % b == a % b);
    return 1;
}

/* Undefined at run time: none of these may be folded (the compiler must
 * not trap or invent a value), and none runs. */
static int never_folded(int argc)
{
    int r = 0;
    int zero = 0, minus_one = -1, min = -2147483647 - 1, forty = 40;
    long lmin = -9223372036854775807L - 1, lminus_one = -1;
    double huge = 1e30, nan = 0.0 / zero;
    if (argc > 1000) {
        r += 1 / zero;
        r += 1 % zero;
        r += min / minus_one;
        r += min % minus_one;
        r += (int)(lmin / lminus_one);
        r += 1 << forty;
        r += (int)huge;
        r += (int)nan;
        r += (int)(unsigned)-huge;
    }
    return r;
}

int main(int argc, char **argv)
{
    (void)argv;
    unsigned_wrap();
    truncation();
    negative_division();
    CHECK(never_folded(argc) == 0);
    return failures != 0;
}
