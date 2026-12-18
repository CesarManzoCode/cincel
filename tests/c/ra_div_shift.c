/* Register allocation under -O1 with the fixed registers of division
 * (%rdx:%rax, and a divisor that may be neither) and of variable shifts
 * (the count in %cl), mixed with more live values than registers: signed
 * and unsigned, 8 to 64 bits, a value divided or shifted by itself, and
 * results checked against an array version and against constants. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

#define LIST16(M)                                                              \
    M(0) M(1) M(2) M(3) M(4) M(5) M(6) M(7) M(8) M(9) M(10) M(11) M(12) M(13)  \
    M(14) M(15)

/* Sixteen values live through sixteen divisions, remainders and shifts. */
static long div_mix(long x, long y)
{
#define DEF_V(i) long v##i = x * (i + 2) + y - i;
    LIST16(DEF_V)
    unsigned long r = 0;
#define STEP_V(i)                                                              \
    r += v##i / (y | 1);                                                       \
    r ^= v##i % ((y & 15) + 3);                                                \
    r += (unsigned long)v##i >> (i + (y & 7));                                 \
    r += ((unsigned long)v##i << (y & 7)) >> (i & 3);
    LIST16(STEP_V)
#define SUM_V(i) r += v##i;
    LIST16(SUM_V)
    return (long)r;
}

static long div_mix_ref(long x, long y)
{
    long v[16];
    for (int i = 0; i < 16; i++)
        v[i] = x * (i + 2) + y - i;
    unsigned long r = 0;
    for (int i = 0; i < 16; i++) {
        r += v[i] / (y | 1);
        r ^= v[i] % ((y & 15) + 3);
        r += (unsigned long)v[i] >> (i + (y & 7));
        r += ((unsigned long)v[i] << (y & 7)) >> (i & 3);
    }
    for (int i = 0; i < 16; i++)
        r += v[i];
    return (long)r;
}

/* Unsigned 32-bit division and shifts by counts that are themselves live
 * afterwards. */
static unsigned udiv_mix(unsigned x, unsigned y)
{
    unsigned a = x / (y | 1), b = x % (y | 1), c = y / ((x & 255) | 1), d = y % ((x & 255) | 1);
    unsigned s1 = y & 31, s2 = x & 31, s3 = (x + y) & 31;
    unsigned e = x << s1, f = y >> s2, g = (x ^ y) << s3, h = a >> s1;
    return a + b * 3 + c * 5 + d * 7 + e + f + g + h + s1 + s2 * 2 + s3 * 4;
}

static unsigned udiv_mix_ref(unsigned x, unsigned y)
{
    volatile unsigned v[11];
    v[0] = x / (y | 1);
    v[1] = x % (y | 1);
    v[2] = y / ((x & 255) | 1);
    v[3] = y % ((x & 255) | 1);
    v[4] = y & 31;
    v[5] = x & 31;
    v[6] = (x + y) & 31;
    v[7] = x << v[4];
    v[8] = y >> v[5];
    v[9] = (x ^ y) << v[6];
    v[10] = v[0] >> v[4];
    return v[0] + v[1] * 3 + v[2] * 5 + v[3] * 7 + v[7] + v[8] + v[9] + v[10] + v[4] +
           v[5] * 2 + v[6] * 4;
}

/* x / x, x % x and a shift whose count is the shifted value. */
static int self_ops(int x)
{
    int q = x / x, r = x % x;
    unsigned s = (unsigned)x << (x & 31);
    unsigned t = (unsigned)x >> (x & 31);
    return q * 1000 + r * 100 + (int)(s ^ t);
}

/* 8- and 16-bit operands, which selection widens to 32 bits. */
static int narrow(signed char a, signed char b, unsigned short c, unsigned short d)
{
    signed char q = (signed char)(a / b);
    signed char r = (signed char)(a % b);
    unsigned short u = (unsigned short)(c / d);
    unsigned short w = (unsigned short)(c % d);
    unsigned short sh = (unsigned short)(c << (d & 7));
    return q * 1000000 + r * 10000 + u * 100 + w + sh;
}

static int narrow_ref(int a, int b, int c, int d)
{
    return (signed char)(a / b) * 1000000 + (signed char)(a % b) * 10000 +
           (unsigned short)(c / d) * 100 + (unsigned short)(c % d) +
           (unsigned short)(c << (d & 7));
}

/* A loop of divisions and shifts with values carried around it. */
static unsigned long collatz_like(unsigned long n, int steps)
{
    unsigned long hi = 0, lo = ~0ul, sum = 0, odd = 0, cnt = 0, rem = 0;
    for (int i = 0; i < steps && n > 1; i++) {
        if (n % 2) {
            n = n * 3 + 1;
            odd++;
        } else {
            n >>= 1;
        }
        rem += n % 7;
        sum += n / 3;
        hi = n > hi ? n : hi;
        lo = n < lo ? n : lo;
        cnt += n >> (i & 15);
    }
    return n + hi + lo + sum + odd * 5 + cnt + rem;
}

static unsigned long collatz_like_ref(unsigned long n, int steps)
{
    volatile unsigned long s[6] = {0, ~0ul, 0, 0, 0, 0};
    for (int i = 0; i < steps && n > 1; i++) {
        if (n % 2) {
            n = n * 3 + 1;
            s[3]++;
        } else {
            n >>= 1;
        }
        s[5] += n % 7;
        s[2] += n / 3;
        s[0] = n > s[0] ? n : s[0];
        s[1] = n < s[1] ? n : s[1];
        s[4] += n >> (i & 15);
    }
    return n + s[0] + s[1] + s[2] + s[3] * 5 + s[4] + s[5];
}

static long gcd(long a, long b)
{
    while (b) {
        long t = a % b;
        a = b;
        b = t;
    }
    return a;
}

int main(void)
{
    for (long x = -9; x < 9; x++)
        for (long y = -5; y < 5; y++)
            CHECK(div_mix(x * 1000003, y * 77 + 1) == div_mix_ref(x * 1000003, y * 77 + 1));
    for (unsigned x = 0; x < 300; x += 7)
        for (unsigned y = 0; y < 300; y += 11)
            CHECK(udiv_mix(x * 2654435761u, y * 40503u) == udiv_mix_ref(x * 2654435761u, y * 40503u));
    CHECK(self_ops(1) == 1000 + (int)((1u << 1) ^ (1u >> 1)));
    CHECK(self_ops(-7) == 1000 + (int)(((unsigned)-7 << 25) ^ ((unsigned)-7 >> 25)));
    CHECK(self_ops(33) == 1000 + (int)((33u << 1) ^ (33u >> 1)));
    for (int a = -128; a < 128; a += 9)
        for (int b = -20; b < 20; b += 3)
            if (b)
                CHECK(narrow((signed char)a, (signed char)b, (unsigned short)(a * 300 + 40000),
                             (unsigned short)(b + 21)) ==
                      narrow_ref(a, b, (unsigned short)(a * 300 + 40000), b + 21));
    CHECK(collatz_like(27, 200) == collatz_like_ref(27, 200));
    CHECK(collatz_like(97, 1000) == collatz_like_ref(97, 1000));
    CHECK(gcd(1071, 462) == 21);
    CHECK(gcd(-48, 18) == -6 || gcd(-48, 18) == 6);
    CHECK(100 / 7 == 14 && div_mix(0, 1) == div_mix_ref(0, 1));
    return failures != 0;
}
