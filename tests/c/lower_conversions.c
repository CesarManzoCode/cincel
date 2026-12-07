/* Conversions and arithmetic made explicit by the lowering: unsigned
 * wrap-around at each width, compound assignments done in the common type
 * and converted back, ++ and -- on every kind of scalar, integer and
 * floating conversions at their limits, and signed and unsigned division,
 * remainder and shifts. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

struct item {
    int v;
    char pad[12];
};

int main(void)
{
    /* Unsigned arithmetic wraps at the width of the type. */
    unsigned u = 0;
    u--;
    CHECK(u == 4294967295u);
    u += 2;
    CHECK(u == 1);
    unsigned char uc = 255;
    uc++;
    CHECK(uc == 0);
    uc -= 20;
    CHECK(uc == 236);
    unsigned short us = 65535;
    us += 1;
    CHECK(us == 0);
    unsigned long long ull = 0;
    ull -= 1;
    CHECK(ull == 18446744073709551615ull);
    CHECK((unsigned)(4294967295u * 4294967295u) == 1);
    CHECK((unsigned char)(200 + 100) == 44);

    /* Compound assignment converts to the common type and back. */
    int i = 7;
    i /= 2.5;
    CHECK(i == 2);
    i = 10;
    i *= 0.55;
    CHECK(i == 5);
    char c = 100;
    c += 27;
    CHECK(c == 127);
    unsigned char small = 10;
    small *= 30;
    CHECK(small == 44);
    double d = 1;
    d += 1u;
    CHECK(d == 2.0);
    unsigned long long shift = 1;
    shift <<= 63;
    CHECK(shift == 0x8000000000000000ull);
    shift >>= 62;
    CHECK(shift == 2);
    long long sll = -16;
    sll >>= 2;
    CHECK(sll == -4);
    int m = 17;
    m %= 5;
    CHECK(m == 2);
    m ^= 7;
    CHECK(m == 5);
    m |= 8;
    m &= 12;
    CHECK(m == 12);
    unsigned mix = 3;
    mix -= 5;
    CHECK(mix == 4294967294u);
    int neg = -1;
    unsigned positive = 1;
    CHECK(neg > positive); /* -1 converts to UINT_MAX */
    CHECK((long)neg < (long)positive);

    /* ++ and -- on pointers, floats and _Bool. */
    struct item items[3] = {{1, {0}}, {2, {0}}, {3, {0}}};
    struct item *ip = items;
    ip++;
    CHECK(ip->v == 2);
    CHECK((++ip)->v == 3);
    CHECK((ip--)->v == 3 && ip->v == 2);
    float fl = 0.5f;
    fl++;
    CHECK(fl == 1.5f);
    double db = 0;
    CHECK(db-- == 0 && db == -1);
    long double ld = 2;
    --ld;
    CHECK(ld == 1);
    _Bool b = 0;
    b++;
    CHECK(b == 1);
    b++;
    CHECK(b == 1);
    b--;
    CHECK(b == 0);
    b--;
    CHECK(b == 1);

    /* Conversions to _Bool test against zero. */
    b = 0.5;
    CHECK(b == 1);
    b = 256;
    CHECK(b == 1);
    b = (int *)0 + 0 != 0;
    CHECK(b == 0);
    b = items;
    CHECK(b == 1);
    b = -0.0;
    CHECK(b == 0);

    /* Integer and floating conversions at their limits. */
    volatile double big = 4e9;
    unsigned ub = big;
    CHECK(ub == 4000000000u);
    volatile double huge = 1.8e19;
    unsigned long long uh = huge;
    CHECK(uh == 18000000000000000000ull);
    volatile float negf = -3.75f;
    int ti = negf;
    CHECK(ti == -3);
    signed char sc = negf;
    CHECK(sc == -3);
    unsigned u2 = 4294967295u;
    double du = u2;
    CHECK(du == 4294967295.0);
    unsigned long long umax = 18446744073709551615ull;
    double dmax = umax;
    CHECK(dmax == 18446744073709551616.0);
    long long smin = -9223372036854775807LL - 1;
    CHECK((double)smin == -9223372036854775808.0);
    unsigned char u8 = 200;
    float f8 = u8;
    CHECK(f8 == 200.0f);
    short s16 = -300;
    long double lds = s16;
    CHECK(lds == -300);
    double back = (float)0.1;
    CHECK(back == (double)0.1f);
    long double ldp = 1.0 / 3;
    CHECK(ldp == (long double)(1.0 / 3));
    CHECK((long)(int)-1 == -1L);
    CHECK((unsigned long)(unsigned)-1 == 4294967295ul);
    CHECK((long)(short)65535 == -1);
    CHECK((int)(unsigned short)-1 == 65535);

    /* Pointers and integers. */
    int x = 5;
    long addr = (long)&x;
    CHECK(*(int *)addr == 5);
    CHECK((char *)&items[2] - (char *)&items[0] == 2 * (long)sizeof(struct item));
    CHECK(&items[2] - &items[0] == 2);

    /* Signed and unsigned division, remainder and shifts. */
    int a = -7, two = 2;
    CHECK(a / two == -3 && a % two == -1);
    CHECK((unsigned)a / 2u == 2147483644u);
    CHECK((unsigned)a % 2u == 1);
    CHECK(a >> 1 == -4);
    CHECK((unsigned)a >> 28 == 15);
    CHECK((int)(1u << 31) >> 31 == -1);
    CHECK(1u << 31 >> 31 == 1);
    long sh = 3;
    CHECK((1 << sh) == 8 && sizeof(1 << sh) == sizeof(int));
    CHECK((1L << 40) >> 40 == 1);

    /* Floating comparisons with NaN. */
    volatile double zero = 0.0;
    double nan = zero / zero;
    CHECK(!(nan == nan));
    CHECK(nan != nan);
    CHECK(!(nan < 1) && !(nan >= 1));

    return failures != 0;
}
