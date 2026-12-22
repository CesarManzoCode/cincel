/* With -fpermissive, comparing pointers to distinct types (C11 6.5.8p2 and
 * 6.5.9p2 constraints) is a warning, not an error, and the comparison is
 * that of the addresses. Csmith's programs do this, with other qualifiers at
 * an inner level or another signedness, and are compiled with -fpermissive
 * (vault/CONTRACT.md, section 7 and D29). Without the option it stays an
 * error
 * (tests/err/expr_compare_distinct_pointers.c). */
#include <stdint.h>

static int32_t g = 7;
static int32_t *volatile *gp_inner;

int main(void)
{
    int32_t *p = &g;
    uint32_t *q = (uint32_t *)&g;
    int32_t **pp = &p;
    int32_t *volatile *vp = &p;
    gp_inner = vp;
    if (!(p == q))
        return 1;
    if (p != q)
        return 2;
    if (!(p <= q) || p < q)
        return 3;
    if (pp != gp_inner)
        return 4;
    return 0;
}
