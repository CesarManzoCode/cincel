/* Register allocation under -O1 around calls: values live across calls
 * (every vector register and the caller-saved general ones are destroyed,
 * so they must sit in %rbx, %r12-%r15 or a spill slot), arguments that
 * swap or repeat parameter registers, calls with stack arguments while
 * many values are live, calls through pointers held in registers, results
 * in %rax:%rdx, %xmm0:%xmm1 and memory, and a jump table indexed by an int
 * returned in %eax. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static int calls;

/* Changes every caller-saved register it can reach: integer and vector
 * arithmetic and a call of its own. */
static int clobber_depth(int d)
{
    double a = d * 1.5, b = a * a, c = b - a;
    long x = d * 7L, y = x * x, z = y ^ x;
    if (d > 0)
        return (int)(c + z) + clobber_depth(d - 1) * 0;
    return (int)(a + b + c) + (int)(x + y + z) * 0;
}

static int opaque(int x)
{
    calls++;
    clobber_depth(3);
    return x + 1;
}

static double fopaque(double x)
{
    calls++;
    clobber_depth(2);
    return x * 2;
}

/* Ten integers and six doubles live across five calls. */
static int across(long x)
{
    long a = x + 1, b = x * 3, c = x ^ 5, d = x - 9, e = x * 4, f = x | 64, g = x * x;
    long h = ~x, i = x / 3 + 1, j = x % 11;
    double p = x * 0.5, q = x + 0.25, r = x * x * 0.125, s = -x, t = 1.0 / (x + 1000), u = 3.5;
    int ok = 1;
    int k = opaque((int)a);
    double m = fopaque(p);
    k += opaque((int)b);
    m += fopaque(q);
    k += opaque(k);
    ok &= a == x + 1 && b == x * 3 && c == (x ^ 5) && d == x - 9 && e == x * 4;
    ok &= f == (x | 64) && g == x * x && h == ~x && i == x / 3 + 1 && j == x % 11;
    ok &= p == x * 0.5 && q == x + 0.25 && r == x * x * 0.125 && s == -x;
    ok &= t == 1.0 / (x + 1000) && u == 3.5;
    ok &= k == (int)(x + 1) + 1 + (int)(x * 3) + 1 + ((int)(x + 1) + 1 + (int)(x * 3) + 1) + 1;
    ok &= m == x * 0.5 * 2 + (x + 0.25) * 2;
    return ok;
}

static long sub(long a, long b)
{
    return a - b;
}

/* The arguments come in %rdi and %rsi and leave swapped. */
static long swap_args(long a, long b)
{
    return sub(b, a);
}

/* One value in several argument registers at once. */
static long weigh6(long a, long b, long c, long d, long e, long f)
{
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f;
}

static long repeat_args(long a, long b)
{
    return weigh6(a, a, b, a, b, b);
}

/* Rotation of the parameters at each level. */
static long rotate(int n, long a, long b, long c)
{
    if (n == 0)
        return a * 100 + b * 10 + c;
    return rotate(n - 1, b, c, a);
}

/* Eight integer and ten double arguments: two of each go on the stack. */
static double many_args(long a, long b, long c, long d, long e, long f, long g, long h,
                        double p0, double p1, double p2, double p3, double p4, double p5,
                        double p6, double p7, double p8, double p9)
{
    return (double)(a - b + c - d + e - f + g - h) + p0 * 1 + p1 * 2 + p2 * 3 + p3 * 4 +
           p4 * 5 + p5 * 6 + p6 * 7 + p7 * 8 + p8 * 9 + p9 * 10;
}

static int many_args_live(long x)
{
    long a = x * 2, b = x + 7, c = x - 3, d = x ^ 0x55, e = x * x, f = x + 100;
    double y = x * 0.5;
    double r1 = many_args(a, b, c, d, e, f, a + b, c + d, y, y + 1, y + 2, y + 3, y + 4, y + 5,
                          y + 6, y + 7, y + 8, y + 9);
    double r2 = many_args(f, e, d, c, b, a, f - e, d - c, y + 9, y + 8, y + 7, y + 6, y + 5,
                          y + 4, y + 3, y + 2, y + 1, y);
    double e1 = (double)(a - b + c - d + e - f + (a + b) - (c + d));
    double e2 = (double)(f - e + d - c + b - a + (f - e) - (d - c));
    for (int k = 0; k < 10; k++) {
        e1 += (y + k) * (k + 1);
        e2 += (y + 9 - k) * (k + 1);
    }
    return r1 == e1 && r2 == e2 && a == x * 2 && f == x + 100;
}

typedef long (*binop)(long, long);

static long add(long a, long b)
{
    return a + b;
}

static long mul(long a, long b)
{
    return a * b;
}

/* The callee address lives in a register while the arguments fill the
 * argument registers. */
static long through_pointers(binop *ops, int n, long x)
{
    long acc = x, keep1 = x * 3, keep2 = x + 11;
    for (int i = 0; i < n; i++)
        acc = ops[i % 2](acc, i + 1) + ops[(i + 1) % 2](keep1, keep2) * 0;
    return acc + keep1 - keep2;
}

static long through_pointers_ref(int n, long x)
{
    long acc = x;
    for (int i = 0; i < n; i++)
        acc = i % 2 ? acc * (i + 1) : acc + (i + 1);
    return acc + x * 3 - (x + 11);
}

struct two_longs {
    long a, b;
};

struct two_doubles {
    double x, y;
};

struct big {
    long v[5];
};

static struct two_longs make_longs(long a)
{
    struct two_longs s = {a, a * 2};
    return s;
}

static struct two_doubles make_doubles(double a)
{
    struct two_doubles s = {a, a / 4};
    return s;
}

static struct big make_big(long a)
{
    struct big s = {{a, a + 1, a + 2, a + 3, a + 4}};
    return s;
}

static int struct_results(long x)
{
    long k1 = x + 1, k2 = x * 5, k3 = x - 2;
    double d1 = x * 0.25, d2 = x + 0.5;
    struct two_longs l = make_longs(x);
    struct two_doubles d = make_doubles((double)x);
    struct big b = make_big(x);
    return l.a == x && l.b == 2 * x && d.x == (double)x && d.y == x / 4.0 && b.v[0] == x &&
           b.v[4] == x + 4 && k1 == x + 1 && k2 == x * 5 && k3 == x - 2 && d1 == x * 0.25 &&
           d2 == x + 0.5;
}

static int neg_int(int x)
{
    return -x;
}

/* A jump table indexed by a 32-bit value that came back in %eax. */
static int table(int x)
{
    switch (neg_int(x)) {
    case -3: return 30;
    case -2: return 20;
    case -1: return 10;
    case 0: return 0;
    case 1: return -10;
    case 2: return -20;
    case 3: return -30;
    case 4: return -40;
    default: return 99;
    }
}

static unsigned utable(unsigned x)
{
    switch ((unsigned)neg_int((int)x)) {
    case 0: return 5;
    case 1: return 6;
    case 2: return 7;
    case 3: return 8;
    case 4: return 9;
    case 5: return 10;
    default: return 0;
    }
}

static signed char narrow_char(int x)
{
    return (signed char)x;
}

static unsigned short narrow_short(int x)
{
    return (unsigned short)x;
}

int main(void)
{
    for (long x = -20; x < 20; x++) {
        CHECK(across(x * 12345));
        CHECK(many_args_live(x * 7));
        CHECK(struct_results(x * 3));
    }
    CHECK(swap_args(10, 3) == -7);
    CHECK(repeat_args(1, 10) == 1 + 2 + 30 + 4 + 50 + 60);
    CHECK(rotate(0, 1, 2, 3) == 123);
    CHECK(rotate(1, 1, 2, 3) == 231);
    CHECK(rotate(2, 1, 2, 3) == 312);
    CHECK(rotate(30, 1, 2, 3) == 123);
    binop ops[2] = {add, mul};
    for (int n = 0; n < 12; n++)
        CHECK(through_pointers(ops, n, 5) == through_pointers_ref(n, 5));
    for (int x = -6; x <= 6; x++) {
        int want = x >= -4 && x <= 3 ? 10 * x : 99;
        CHECK(table(x) == want);
    }
    for (unsigned x = 0; x < 8; x++) {
        unsigned n = (unsigned)-(int)x;
        CHECK(utable(x) == (n <= 5 ? n + 5 : 0));
    }
    CHECK(narrow_char(0x1ff) == -1);
    CHECK(narrow_short(-1) == 0xffff);
    CHECK(calls > 0);
    return failures != 0;
}
