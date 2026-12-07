/* Conversions (C11 6.3): integer to integer with wraparound modulo 2^N,
 * floating to integer by truncation, integer to floating, _Bool, the usual
 * arithmetic conversions between signed and unsigned operands, and
 * explicit casts between pointers and integers. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

int main(void)
{
    /* integer to integer */
    unsigned char uc = 300;
    CHECK(uc == 44);
    signed char sc = (signed char)200;
    CHECK(sc == -56);
    unsigned u = -1;
    CHECK(u == 4294967295u);
    long l = (int)4294967295u;
    CHECK(l == -1);
    unsigned long long ull = -1;
    CHECK(ull == 18446744073709551615ull);
    short s = (short)65535;
    CHECK(s == -1);

    /* _Bool: every nonzero value becomes 1 */
    _Bool b = 256;
    CHECK(b == 1);
    b = 0.5;
    CHECK(b == 1);
    b = (void *)0;
    CHECK(b == 0);
    int x;
    b = &x;
    CHECK(b == 1);

    /* floating to integer truncates toward zero */
    int i = 3.99;
    CHECK(i == 3);
    i = -3.99;
    CHECK(i == -3);
    unsigned long ul = 1e19;
    CHECK(ul == 10000000000000000000ul);
    long double ld = 123.75L;
    long ll = ld;
    CHECK(ll == 123);

    /* integer to floating */
    double d = 9007199254740993LL; /* 2^53 + 1 rounds to even */
    CHECK(d == 9007199254740992.0);
    float f = 16777217; /* 2^24 + 1 */
    CHECK(f == 16777216.0f);
    d = 18446744073709551615ull;
    CHECK(d == 18446744073709551616.0);

    /* usual arithmetic conversions */
    CHECK(-1 < 0u == 0);           /* -1 becomes UINT_MAX */
    CHECK(-1L < 0u);               /* unsigned int fits in long */
    CHECK(-1LL < 0ull == 0);
    CHECK(sizeof(1 + 1L) == sizeof(long));
    CHECK(sizeof(1u + 1L) == sizeof(long));
    CHECK(sizeof(1 + 1.0f) == sizeof(float));
    CHECK(sizeof(1.0f + 1.0) == sizeof(double));
    CHECK(sizeof(1.0 + 1.0L) == sizeof(long double));
    CHECK(1u - 2 == 4294967295u);
    CHECK((unsigned char)250 + (unsigned char)10 == 260);

    /* casts between pointers and integers */
    int arr[4];
    unsigned long addr = (unsigned long)&arr[1];
    CHECK((int *)addr == &arr[1]);
    CHECK((char *)&arr[1] - (char *)&arr[0] == sizeof(int));
    void *vp = arr;
    int *ip = vp;
    CHECK(ip == arr);

    /* explicit conversions of floating values */
    CHECK((int)(float)0.1 == 0);
    CHECK((float)1 / 3 == 1.0f / 3.0f);
    CHECK((double)(float)0.1 != 0.1);
    return failures != 0;
}
