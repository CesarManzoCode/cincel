/* Leaving SSA under -O1: the swap problem (phi nodes of one block that
 * read each other, `a, b = b, a` in a loop, three-way rotations, a value
 * swapped with itself) and the lost copy problem (a loop variable read
 * after the loop exits through a block that also has the back edge). */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

/* a, b = b, a, n times. */
static void swap_n(int n, int *ra, int *rb)
{
    int a = 1, b = 2;
    for (int i = 0; i < n; i++) {
        int t = a;
        a = b;
        b = t;
    }
    *ra = a;
    *rb = b;
}

/* Fibonacci: a, b = b, a + b. */
static unsigned long fib(int n)
{
    unsigned long a = 0, b = 1;
    while (n-- > 0) {
        unsigned long t = a + b;
        a = b;
        b = t;
    }
    return a;
}

/* a, b, c = b, c, a: a cycle of three phi nodes. */
static int rotate3(int n)
{
    int a = 1, b = 2, c = 3;
    for (int i = 0; i < n; i++) {
        int t = a;
        a = b;
        b = c;
        c = t;
    }
    return a * 100 + b * 10 + c;
}

/* Two independent cycles and a chain in the same block: a <-> b, c <-> d,
 * e = f, f = g. */
static long cycles(int n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7;
    for (int i = 0; i < n; i++) {
        long ta = a, tc = c;
        a = b;
        b = ta;
        c = d;
        d = tc;
        e = f;
        f = g;
        g = g + 1;
    }
    return a + 10 * b + 100 * c + 1000 * d + 10000 * e + 100000 * f + 1000000 * g;
}

/* The lost copy problem: x before the increment is the result after the
 * loop exits from the block that also branches back. */
static int lost_copy(int n)
{
    int x = 0, prev;
    do {
        prev = x;
        x = x + 1;
    } while (x < n);
    return prev;
}

/* The same, with the swap on the back edge and both values read after. */
static int lost_swap(int n)
{
    int a = 10, b = 20, k = 0;
    for (;;) {
        int t = a;
        a = b;
        b = t;
        if (++k >= n)
            break;
    }
    return a * 1000 + b * 10 + k;
}

/* A swap guarded by a condition: the phi nodes see the swapped and the
 * unswapped values from different predecessors. */
static int cond_swap(int n)
{
    int lo = 9, hi = 1;
    for (int i = 0; i < n; i++) {
        if (lo > hi) {
            int t = lo;
            lo = hi;
            hi = t;
        }
        lo += i;
    }
    return lo * 100 + hi;
}

/* Floating-point and long double swaps. */
static double fswap(int n)
{
    double x = 1.5, y = -2.25;
    long double p = 3.0L, q = 4.0L;
    for (int i = 0; i < n; i++) {
        double t = x;
        x = y;
        y = t;
        long double u = p;
        p = q;
        q = u;
    }
    return x * 1000 + y + (double)(p * 10 + q);
}

/* Swapping a variable with itself through a temporary. */
static int self_swap(int n)
{
    int a = 5;
    for (int i = 0; i < n; i++) {
        int t = a;
        a = t;
    }
    return a;
}

/* Bubble sort of locals: many conditional swaps. */
static int sort3(int x, int y, int z)
{
    for (int pass = 0; pass < 2; pass++) {
        if (x > y) {
            int t = x;
            x = y;
            y = t;
        }
        if (y > z) {
            int t = y;
            y = z;
            z = t;
        }
    }
    return x * 100 + y * 10 + z;
}

int main(void)
{
    int a, b;
    swap_n(0, &a, &b);
    CHECK(a == 1 && b == 2);
    swap_n(7, &a, &b);
    CHECK(a == 2 && b == 1);
    swap_n(10, &a, &b);
    CHECK(a == 1 && b == 2);
    CHECK(fib(0) == 0);
    CHECK(fib(1) == 1);
    CHECK(fib(50) == 12586269025UL);
    CHECK(rotate3(0) == 123);
    CHECK(rotate3(1) == 231);
    CHECK(rotate3(2) == 312);
    CHECK(rotate3(3) == 123);
    CHECK(rotate3(4) == 231);
    /* n = 3: a, b swapped 3 times -> 2, 1; c, d -> 4, 3; e, f, g -> 8, 9, 10 */
    CHECK(cycles(3) == 2 + 10 * 1 + 100 * 4 + 1000 * 3 + 10000 * 8 + 100000 * 9 + 1000000 * 10L);
    CHECK(cycles(0) == 1 + 20 + 300 + 4000 + 50000 + 600000 + 7000000L);
    CHECK(lost_copy(1) == 0);
    CHECK(lost_copy(5) == 4);
    CHECK(lost_swap(1) == 20 * 1000 + 10 * 10 + 1);
    CHECK(lost_swap(2) == 10 * 1000 + 20 * 10 + 2);
    CHECK(lost_swap(5) == 20 * 1000 + 10 * 10 + 5);
    /* i = 0: swap -> lo 1, hi 9; then lo 1, 2, 4, 7, 11 for i = 0 .. 4;
     * i = 5: 11 > 9 -> swap -> lo 9, hi 11, lo 14 */
    CHECK(cond_swap(5) == 11 * 100 + 9);
    CHECK(cond_swap(6) == 14 * 100 + 11);
    CHECK(cond_swap(0) == 9 * 100 + 1);
    CHECK(fswap(1) == -2250 + 1.5 + 43);
    CHECK(fswap(2) == 1500 - 2.25 + 34);
    CHECK(self_swap(3) == 5);
    CHECK(sort3(3, 2, 1) == 123);
    CHECK(sort3(2, 3, 1) == 123);
    CHECK(sort3(1, 1, 0) == 11);
    return failures != 0;
}
