/* __builtin_add_overflow, __builtin_sub_overflow and __builtin_mul_overflow
 * (CONTRACT 2.6): the result is the infinitely precise one wrapped to the
 * type of *p, and the return value says whether it did not fit; operands
 * and result may have any integer types, signed or not, of any width. */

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

int main(void)
{
    volatile int imax = 2147483647, imin = -2147483647 - 1, one = 1, minus1 = -1;
    volatile long lmax = LMAX, lmin = LMIN;
    volatile unsigned long ulmax = ULMAX, ul3 = 3;
    volatile unsigned char uc = 200;
    int ri;
    long rl;
    unsigned ru;
    unsigned long rul;
    signed char rsc;
    unsigned char ruc;
    short rs;

    /* int result */
    CHECK(!__builtin_add_overflow(one, one, &ri) && ri == 2);
    CHECK(__builtin_add_overflow(imax, one, &ri) && ri == imin);
    CHECK(__builtin_sub_overflow(imin, one, &ri) && ri == imax);
    CHECK(!__builtin_sub_overflow(minus1, imax, &ri) && ri == imin);
    CHECK(__builtin_mul_overflow(imax, 2, &ri) && ri == -2);
    CHECK(!__builtin_mul_overflow(imin, one, &ri) && ri == imin);
    CHECK(__builtin_mul_overflow(imin, minus1, &ri) && ri == imin);

    /* long result, with the 64-bit limits */
    CHECK(__builtin_add_overflow(lmax, 1, &rl) && rl == lmin);
    CHECK(!__builtin_add_overflow(lmax, lmin, &rl) && rl == -1);
    CHECK(__builtin_sub_overflow(lmin, 1, &rl) && rl == lmax);
    CHECK(!__builtin_sub_overflow(-1, lmax, &rl) && rl == lmin);
    CHECK(__builtin_sub_overflow(0, lmin, &rl) && rl == lmin);
    CHECK(__builtin_mul_overflow(lmin, -1, &rl) && rl == lmin);
    CHECK(!__builtin_mul_overflow(lmax, -1, &rl) && rl == -lmax);
    CHECK(__builtin_mul_overflow(lmax, lmax, &rl) && rl == 1);
    CHECK(!__builtin_mul_overflow(0x100000000l, 0x7fffffffl, &rl) && rl == 0x7fffffff00000000l);
    CHECK(__builtin_mul_overflow(0x100000000l, 0x80000000l, &rl) && rl == lmin);

    /* unsigned results: a negative exact value overflows */
    CHECK(__builtin_sub_overflow(0u, 1u, &ru) && ru == 0xffffffffu);
    CHECK(__builtin_add_overflow(minus1, 0, &ru) && ru == 0xffffffffu);
    CHECK(!__builtin_add_overflow(minus1, 2, &ru) && ru == 1);
    CHECK(__builtin_add_overflow(ulmax, 1, &rul) && rul == 0);
    CHECK(!__builtin_add_overflow(ulmax, -1, &rul) && rul == ULMAX - 1);
    CHECK(!__builtin_mul_overflow(ul3, 0x5555555555555555ul, &rul) && rul == ULMAX);
    CHECK(__builtin_mul_overflow(ul3, 0x5555555555555556ul, &rul) && rul == 2);
    CHECK(!__builtin_sub_overflow(lmin, lmin, &rul) && rul == 0);
    CHECK(!__builtin_add_overflow(lmax, lmax, &rul) && rul == ULMAX - 1);
    CHECK(__builtin_mul_overflow(-1, 1, &rul) && rul == ULMAX);

    /* signed results from unsigned operands */
    CHECK(__builtin_add_overflow(ulmax, 0, &rl) && rl == -1);
    CHECK(!__builtin_sub_overflow(0ul, (unsigned long)LMAX + 1, &rl) && rl == lmin);
    CHECK(__builtin_sub_overflow(0ul, (unsigned long)LMAX + 2, &rl) && rl == lmax);

    /* narrow results */
    CHECK(!__builtin_add_overflow(100, 27, &rsc) && rsc == 127);
    CHECK(__builtin_add_overflow(100, 28, &rsc) && rsc == -128);
    CHECK(!__builtin_sub_overflow(-100, 28, &rsc) && rsc == -128);
    CHECK(__builtin_add_overflow(uc, uc, &ruc) && ruc == 144);
    CHECK(!__builtin_mul_overflow(uc, 1, &ruc) && ruc == 200);
    CHECK(__builtin_mul_overflow(uc, uc, &rs) && rs == (short)40000);
    CHECK(!__builtin_mul_overflow(-181, 181, &rs) && rs == -32761);

    /* the operands are evaluated once */
    int k = 0, m = 0;
    CHECK(!__builtin_add_overflow(k++, m++ + 1, &ri) && ri == 1 && k == 1 && m == 1);
    volatile int vr;
    CHECK(__builtin_mul_overflow(imax, imax, &vr) && vr == 1);

    if (failures)
        return 1;
    return 0;
}
