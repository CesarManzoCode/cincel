/* Register allocation under -O1: functions with more live values than the
 * 14 general and 16 vector registers, in straight code, in loops and in
 * nested loops, with integers of every width, doubles and floats. Every
 * result is checked against the same computation done one element at a
 * time through an array, whose elements stay in memory. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

#define LIST32(M)                                                              \
    M(0) M(1) M(2) M(3) M(4) M(5) M(6) M(7) M(8) M(9) M(10) M(11) M(12) M(13)  \
    M(14) M(15) M(16) M(17) M(18) M(19) M(20) M(21) M(22) M(23) M(24) M(25)    \
    M(26) M(27) M(28) M(29) M(30) M(31)
#define LIST32R(M)                                                             \
    M(31) M(30) M(29) M(28) M(27) M(26) M(25) M(24) M(23) M(22) M(21) M(20)    \
    M(19) M(18) M(17) M(16) M(15) M(14) M(13) M(12) M(11) M(10) M(9) M(8)      \
    M(7) M(6) M(5) M(4) M(3) M(2) M(1) M(0)

/* 32 unsigned values, all defined before the first is read. */
static unsigned many_ints(unsigned x)
{
#define DEF_U(i) unsigned a##i = x * (2u * i + 3u) + (unsigned)i;
    LIST32(DEF_U)
    unsigned r = 0;
#define USE_U(i) r = (r ^ a##i) * 31u + a##i;
    LIST32R(USE_U)
    return r;
}

static unsigned many_ints_ref(unsigned x)
{
    unsigned a[32];
    for (unsigned i = 0; i < 32; i++)
        a[i] = x * (2u * i + 3u) + i;
    unsigned r = 0;
    for (int i = 31; i >= 0; i--)
        r = (r ^ a[i]) * 31u + a[i];
    return r;
}

/* 32 doubles live at once: the same operations in the same order give the
 * same bits as the array version. */
static double many_doubles(double x)
{
#define DEF_D(i) double d##i = x * (i + 0.5) - i;
    LIST32(DEF_D)
    double r = 0;
#define USE_D(i) r = r * 0.75 + d##i;
    LIST32R(USE_D)
    return r;
}

static double many_doubles_ref(double x)
{
    double d[32];
    for (int i = 0; i < 32; i++)
        d[i] = x * (i + 0.5) - i;
    double r = 0;
    for (int i = 31; i >= 0; i--)
        r = r * 0.75 + d[i];
    return r;
}

/* Integers of 1, 2, 4 and 8 bytes and floats and doubles at once, so that
 * byte registers such as %sil and %r12b are used under pressure. */
static long mixed(long x)
{
#define DEF_M(i)                                                               \
    signed char c##i = (signed char)(x + i);                                   \
    short s##i = (short)(x * i - 7);                                           \
    long l##i = x * 1000003L + i;                                              \
    float f##i = (float)(x + i) * 0.5f;
    LIST32(DEF_M)
    long r = 0;
#define USE_M(i) r = r * 3 + c##i + s##i + l##i + (long)(f##i * 4.0f);
    LIST32R(USE_M)
    return r;
}

static long mixed_ref(long x)
{
    signed char c[32];
    short s[32];
    long l[32];
    float f[32];
    for (int i = 0; i < 32; i++) {
        c[i] = (signed char)(x + i);
        s[i] = (short)(x * i - 7);
        l[i] = x * 1000003L + i;
        f[i] = (float)(x + i) * 0.5f;
    }
    long r = 0;
    for (int i = 31; i >= 0; i--)
        r = r * 3 + c[i] + s[i] + l[i] + (long)(f[i] * 4.0f);
    return r;
}

/* Twenty accumulators carried around a loop: all live across the back
 * edge, where spill costs weigh most. */
static unsigned long accumulators(int n)
{
    unsigned long s0 = 0, s1 = 1, s2 = 2, s3 = 3, s4 = 4, s5 = 5, s6 = 6, s7 = 7, s8 = 8;
    unsigned long s9 = 9, s10 = 10, s11 = 11, s12 = 12, s13 = 13, s14 = 14, s15 = 15;
    unsigned long s16 = 16, s17 = 17, s18 = 18, s19 = 19;
    for (int i = 0; i < n; i++) {
        s0 += i;
        s1 ^= s0 << 1;
        s2 += s1 >> 2;
        s3 -= s2 * 3;
        s4 += s3 ^ i;
        s5 = s5 * 5 + s4;
        s6 += s5 & 0xffff;
        s7 ^= s6 + i;
        s8 += s7 >> 3;
        s9 -= s8 | 1;
        s10 += s9 * 7;
        s11 ^= s10;
        s12 += s11 >> 1;
        s13 = s13 * 3 - s12;
        s14 += s13 & 0xff;
        s15 ^= s14 << 2;
        s16 += s15 % 1000;
        s17 -= s16;
        s18 += s17 ^ s0;
        s19 = s19 * 31 + s18;
    }
    return s0 + s1 + s2 + s3 + s4 + s5 + s6 + s7 + s8 + s9 + s10 + s11 + s12 + s13 + s14 +
           s15 + s16 + s17 + s18 + s19;
}

static unsigned long accumulators_ref(int n)
{
    unsigned long s[20];
    for (int k = 0; k < 20; k++)
        s[k] = (unsigned long)k;
    for (int i = 0; i < n; i++) {
        s[0] += i;
        s[1] ^= s[0] << 1;
        s[2] += s[1] >> 2;
        s[3] -= s[2] * 3;
        s[4] += s[3] ^ i;
        s[5] = s[5] * 5 + s[4];
        s[6] += s[5] & 0xffff;
        s[7] ^= s[6] + i;
        s[8] += s[7] >> 3;
        s[9] -= s[8] | 1;
        s[10] += s[9] * 7;
        s[11] ^= s[10];
        s[12] += s[11] >> 1;
        s[13] = s[13] * 3 - s[12];
        s[14] += s[13] & 0xff;
        s[15] ^= s[14] << 2;
        s[16] += s[15] % 1000;
        s[17] -= s[16];
        s[18] += s[17] ^ s[0];
        s[19] = s[19] * 31 + s[18];
    }
    unsigned long r = 0;
    for (int k = 0; k < 20; k++)
        r += s[k];
    return r;
}

/* Values live across the outer loop only, and pressure inside the inner
 * one: the inner temporaries should keep registers. */
static double nested(int n)
{
    double o0 = 1, o1 = 2, o2 = 3, o3 = 4, o4 = 5, o5 = 6, o6 = 7, o7 = 8, o8 = 9;
    double total = 0;
    for (int i = 0; i < n; i++) {
        double a = i, b = i * 0.5, c = i + 0.25, d = 1.0 / (i + 1);
        for (int j = 0; j < n; j++) {
            double t = a * j + b;
            double u = t * c - d;
            double v = u + a - b * c;
            double w = v * d + t;
            total += t + u + v + w;
            a += 0.001;
        }
        total += o0 * i + o1 - o2 + o3 * o4 - o5 + o6 * o7 - o8;
        o0 += 0.5;
        o8 -= 0.25;
    }
    return total;
}

static double nested_ref(int n)
{
    volatile double o[9] = {1, 2, 3, 4, 5, 6, 7, 8, 9};
    volatile double total = 0;
    for (int i = 0; i < n; i++) {
        volatile double a = i, b = i * 0.5, c = i + 0.25, d = 1.0 / (i + 1);
        for (int j = 0; j < n; j++) {
            double t = a * j + b;
            double u = t * c - d;
            double v = u + a - b * c;
            double w = v * d + t;
            total += t + u + v + w;
            a += 0.001;
        }
        total += o[0] * i + o[1] - o[2] + o[3] * o[4] - o[5] + o[6] * o[7] - o[8];
        o[0] += 0.5;
        o[8] -= 0.25;
    }
    return total;
}

/* A value defined before a long stretch of pressure and read only at the
 * end: the cheapest to spill. */
static int long_lived(int x)
{
    int keep = x * 17 + 3;
#define DEF_L(i) int b##i = x + i * i;
    LIST32(DEF_L)
    int r = 0;
#define USE_L(i) r += b##i * (i + 1);
    LIST32R(USE_L)
    return r ^ keep;
}

static int long_lived_ref(int x)
{
    int b[32];
    for (int i = 0; i < 32; i++)
        b[i] = x + i * i;
    int r = 0;
    for (int i = 31; i >= 0; i--)
        r += b[i] * (i + 1);
    return r ^ (x * 17 + 3);
}

int main(void)
{
    for (unsigned x = 0; x < 50; x++) {
        CHECK(many_ints(x * 2654435761u) == many_ints_ref(x * 2654435761u));
        CHECK(many_doubles(x * 1.25 - 3) == many_doubles_ref(x * 1.25 - 3));
        CHECK(mixed((long)x * 977 - 20000) == mixed_ref((long)x * 977 - 20000));
        CHECK(long_lived((int)x - 25) == long_lived_ref((int)x - 25));
    }
    CHECK(accumulators(0) == accumulators_ref(0));
    CHECK(accumulators(1) == accumulators_ref(1));
    CHECK(accumulators(1000) == accumulators_ref(1000));
    CHECK(nested(0) == nested_ref(0));
    CHECK(nested(30) == nested_ref(30));
    return failures != 0;
}
