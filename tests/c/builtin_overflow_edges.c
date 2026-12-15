/* Edge cases of __builtin_add_overflow, __builtin_sub_overflow and
 * __builtin_mul_overflow (CONTRACT 2.6): operands of mixed signedness and
 * widths, results narrower and wider than the operands, the extremes of
 * long and unsigned long, constant operands, and each operand evaluated
 * once. */
int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

#define LMAX 0x7fffffffffffffffl
#define LMIN (-LMAX - 1)
#define ULMAX 0xfffffffffffffffful

static int evals;
static long once(long v)
{
    evals++;
    return v;
}

int main(void)
{
    volatile long lmax = LMAX, lmin = LMIN, m1 = -1, zero = 0;
    volatile unsigned long ulmax = ULMAX, ubig = 0x8000000000000000ul;
    volatile int imin = -2147483647 - 1;
    long rl;
    unsigned long rul;
    int ri;
    unsigned ru;
    signed char rsc;
    unsigned char ruc;
    _Bool ok;

    /* long extremes */
    CHECK(__builtin_mul_overflow(lmin, m1, &rl) && rl == LMIN);
    CHECK(__builtin_sub_overflow(zero, lmin, &rl) && rl == LMIN);
    CHECK(!__builtin_add_overflow(lmin, lmax, &rl) && rl == -1);
    CHECK(__builtin_mul_overflow(lmax, lmax, &rl) && rl == 1);
    CHECK(!__builtin_mul_overflow(lmin, 1, &rl) && rl == LMIN);
    CHECK(!__builtin_mul_overflow(zero, lmin, &rl) && rl == 0);

    /* unsigned long extremes */
    CHECK(__builtin_add_overflow(ulmax, 1ul, &rul) && rul == 0);
    CHECK(__builtin_sub_overflow(0ul, 1ul, &rul) && rul == ULMAX);
    CHECK(__builtin_mul_overflow(ubig, 2ul, &rul) && rul == 0);
    CHECK(!__builtin_mul_overflow(ulmax, 1ul, &rul) && rul == ULMAX);

    /* Signed operands into an unsigned result: negative results overflow. */
    CHECK(__builtin_sub_overflow(1, 2, &ru) && ru == 0xffffffffu);
    CHECK(__builtin_add_overflow(m1, 0, &rul) && rul == ULMAX);
    CHECK(!__builtin_add_overflow(m1, 1, &rul) && rul == 0);
    CHECK(__builtin_mul_overflow(m1, m1, &ru) == 0 && ru == 1);

    /* Unsigned operands into a signed result. */
    CHECK(__builtin_add_overflow(ulmax, 0ul, &rl) && rl == -1);
    CHECK(!__builtin_sub_overflow(ulmax, ulmax, &rl) && rl == 0);
    CHECK(__builtin_add_overflow(ubig, 0, &rl) && rl == LMIN);
    CHECK(!__builtin_add_overflow(ubig, lmin, &rl) && rl == 0);

    /* Results narrower than the operands. */
    CHECK(__builtin_add_overflow(100, 27, &rsc) == 0 && rsc == 127);
    CHECK(__builtin_add_overflow(100, 28, &rsc) && rsc == -128);
    CHECK(!__builtin_sub_overflow(-100, 28, &rsc) && rsc == -128);
    CHECK(__builtin_sub_overflow(-100, 29, &rsc) && rsc == 127);
    CHECK(!__builtin_mul_overflow(15, 17, &ruc) && ruc == 255);
    CHECK(__builtin_mul_overflow(16, 16, &ruc) && ruc == 0);
    CHECK(__builtin_add_overflow(lmax, 0, &ri) && ri == -1);
    CHECK(!__builtin_add_overflow(imin, 0l, &ri) && ri == imin);

    /* Results wider than the operands never overflow here. */
    CHECK(!__builtin_mul_overflow(imin, imin, &rl) && rl == 0x4000000000000000l);
    CHECK(!__builtin_add_overflow(0xffffffffu, 0xffffffffu, &rl) && rl == 0x1fffffffel);

    /* A _Bool can receive the overflow flag; constants fold the same. */
    ok = __builtin_add_overflow(2147483647, 1, &ri);
    CHECK(ok && ri == imin);
    CHECK(__builtin_mul_overflow(LMIN, -1l, &rl) && rl == LMIN);

    /* Each operand and the pointer are evaluated exactly once. */
    long arr[2] = {0, 0};
    int k = 0;
    evals = 0;
    CHECK(!__builtin_add_overflow(once(3), once(4), &arr[k++]) && arr[0] == 7);
    CHECK(evals == 2 && k == 1);
    return failures != 0;
}
