/* Integer arithmetic of the x86-64 generator at every width and sign:
 * wrapping, multiplication (8-bit through 32-bit products), division and
 * remainder with and without sign (INT_MIN / -1 is undefined and avoided),
 * shifts up to width - 1, comparisons and conversions between widths. The
 * operands come through volatile objects so that nothing is folded. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static volatile signed char sc_m = -128, sc_p = 127, sc_3 = 3, sc_n7 = -7;
static volatile unsigned char uc_max = 255, uc_7 = 7, uc_200 = 200;
static volatile short s_min = -32768, s_n100 = -100, s_7 = 7;
static volatile unsigned short us_max = 65535, us_300 = 300;
static volatile int i_min = -2147483647 - 1, i_max = 2147483647, i_n7 = -7, i_2 = 2, i_m1 = -1;
static volatile unsigned u_max = 4294967295u, u_7 = 7, u_big = 3000000000u;
static volatile long l_min = -9223372036854775807L - 1, l_max = 9223372036854775807L;
static volatile long l_n7 = -7, l_2 = 2, l_m1 = -1;
static volatile unsigned long ul_max = 18446744073709551615UL, ul_10 = 10;
static volatile long long ll_big = 0x123456789abcdefLL;

static void test_wrapping(void)
{
    unsigned char uc = uc_max;
    uc++;
    CHECK(uc == 0);
    unsigned short us = us_max;
    us += 2;
    CHECK(us == 1);
    unsigned u = u_max;
    u += 1;
    CHECK(u == 0);
    unsigned long ul = ul_max;
    ul *= 2;
    CHECK(ul == 18446744073709551614UL);
    CHECK((unsigned char)(uc_200 + uc_200) == 144);
    CHECK(uc_200 + uc_200 == 400); /* promoted to int */
    CHECK((signed char)(sc_p + 1) == -128);
    CHECK((short)(s_min - 1) == 32767);
    CHECK(i_max - 1 == 2147483646);
    CHECK(l_min + 1 == -9223372036854775807L);
    CHECK(-(unsigned)u_7 == 4294967289u);
    CHECK(~u_7 == 4294967288u);
    CHECK(~l_n7 == 6);
}

static void test_multiplication(void)
{
    signed char a = sc_n7, b = sc_3;
    signed char p = (signed char)(a * b);
    CHECK(p == -21);
    unsigned char ua = uc_200, ub = uc_7;
    unsigned char up = (unsigned char)(ua * ub);
    CHECK(up == (1400 & 255));
    short sp = (short)(s_n100 * s_7 * s_7 * s_7);
    CHECK(sp == -34300 + 65536);
    CHECK(i_n7 * i_2 == -14);
    CHECK(u_big * 2u == 1705032704u);
    CHECK(l_n7 * l_2 == -14);
    CHECK(l_2 * 4611686018427387903L == 9223372036854775806L);
    CHECK(ul_max * ul_max == 1);
    CHECK(ll_big * 16 == 0x123456789abcdef0LL);
}

static void test_division(void)
{
    CHECK(i_n7 / i_2 == -3);
    CHECK(i_n7 % i_2 == -1);
    CHECK(7 / -i_2 == -3);
    CHECK(7 % -i_2 == 1);
    CHECK(i_min / i_2 == -1073741824);
    CHECK(i_min % i_2 == 0);
    CHECK(i_min / 1 == i_min);
    CHECK(i_max / i_m1 == -2147483647);
    CHECK(u_max / u_7 == 613566756u);
    CHECK(u_max % u_7 == 3u);
    CHECK(u_big / 3u == 1000000000u);
    CHECK(l_n7 / l_2 == -3);
    CHECK(l_n7 % l_2 == -1);
    CHECK(l_min / l_2 == -4611686018427387904L);
    CHECK(l_max / l_m1 == -9223372036854775807L);
    CHECK(ul_max / ul_10 == 1844674407370955161UL);
    CHECK(ul_max % ul_10 == 5);
    signed char c = sc_n7;
    CHECK(c / sc_3 == -2);
    CHECK(c % sc_3 == -1);
    CHECK(sc_m / sc_n7 == 18);
    unsigned char d = uc_max;
    CHECK(d / uc_7 == 36);
    CHECK(d % uc_7 == 3);
    CHECK(s_min / s_7 == -4681);
    CHECK(s_min % s_7 == -1);
    CHECK(us_max / us_300 == 218);
    CHECK(us_max % us_300 == 135);
}

static void test_shifts(void)
{
    volatile int n0 = 0, n1 = 1, n7 = 7, n15 = 15, n31 = 31, n63 = 63;
    CHECK(1u << n31 == 2147483648u);
    CHECK(u_max >> n31 == 1);
    CHECK(i_min >> n31 == -1);
    CHECK(i_max >> n31 == 0);
    CHECK(i_n7 >> n1 == -4);
    CHECK((unsigned)i_n7 >> n1 == 2147483644u);
    CHECK(1UL << n63 == 9223372036854775808UL);
    CHECK(ul_max >> n63 == 1);
    CHECK(l_min >> n63 == -1);
    CHECK(l_n7 >> n1 == -4);
    CHECK(ul_max >> n0 == ul_max);
    CHECK(u_7 << n0 == 7);
    CHECK((unsigned char)(uc_max << n7) == 128);
    CHECK(uc_max << n15 == 255 << 15);
    CHECK(sc_m >> n7 == -1);
    CHECK((unsigned short)(us_max << n15) == 32768);
    CHECK(ll_big >> 60 == 0);
    CHECK(ll_big << 4 >> 4 == ll_big);
    unsigned long x = 1;
    for (int k = 0; k < 64; k++)
        x = x << 1 | x >> 63;
    CHECK(x == 1);
    int y = 1;
    y <<= n15;
    y >>= n7;
    CHECK(y == 256);
}

static void test_comparisons(void)
{
    CHECK(i_n7 < i_2);
    CHECK(!(i_n7 > i_2));
    CHECK((unsigned)i_n7 > (unsigned)i_2);
    CHECK(u_big > (unsigned)i_max);
    CHECK(l_min < l_max);
    CHECK((unsigned long)l_min > (unsigned long)l_max);
    CHECK(sc_m < sc_p);
    CHECK(uc_200 > uc_7);
    CHECK(s_min <= s_n100);
    CHECK(us_max >= us_300);
    CHECK(i_n7 <= -7 && i_n7 >= -7 && i_n7 == -7 && i_n7 != 7);
    int r = (i_2 > i_n7) + (i_2 < i_n7) * 10 + (i_2 == 2) * 100;
    CHECK(r == 101);
}

static void test_conversions(void)
{
    long l = i_n7;
    CHECK(l == -7);
    unsigned long ul = (unsigned)i_n7;
    CHECK(ul == 4294967289UL);
    unsigned long ul2 = (unsigned long)i_n7;
    CHECK(ul2 == 18446744073709551609UL);
    int t = (int)ll_big;
    CHECK(t == (int)0x89abcdef);
    short s = (short)i_max;
    CHECK(s == -1);
    signed char c = (signed char)us_300;
    CHECK(c == 44);
    unsigned char uc = (unsigned char)sc_m;
    CHECK(uc == 128);
    int fromuc = uc_max;
    CHECK(fromuc == 255);
    int fromsc = sc_m;
    CHECK(fromsc == -128);
    long fromus = us_max;
    CHECK(fromus == 65535);
    long froms = s_min;
    CHECK(froms == -32768);
    _Bool b = (_Bool)ll_big;
    CHECK(b == 1);
    _Bool z = (_Bool)(ll_big & 0);
    CHECK(z == 0);
    char *p = (char *)16;
    long pi = (long)p;
    CHECK(pi == 16);
}

int main(void)
{
    test_wrapping();
    test_multiplication();
    test_division();
    test_shifts();
    test_comparisons();
    test_conversions();
    return failures != 0;
}
