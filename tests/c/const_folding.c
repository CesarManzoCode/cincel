/* Constant expressions in static initializers (C11 6.6): integer and
 * floating arithmetic folded in the precision of each type, infinities
 * from out-of-range constants and NaN from 0.0f / 0.0f (the portable
 * HUGE_VAL and NAN of <math.h>), address constants of objects, functions,
 * array elements, members and string literals, null pointers, and
 * conversions inside the constant expressions. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

struct rec {
    int a;
    double b;
    int arr[4];
};

static struct rec target;
static int table[10];
int main(void);

static double inf = 1e10000;
static float inff = 1e10000f;
static double neg_inf = -1e10000;
static float nan_f = 0.0f / 0.0f;
static double div_inf = 1.0 / 0.0;
static long double big_ld = 1e4000L;
static double third = 1.0 / 3.0;
static float third_f = 1.0f / 3.0f;
static double sum = 0.1 + 0.2;
static float sum_f = 0.1f + 0.2f;
static double from_int = 9007199254740993LL;
static int from_double = (int)(2.5 * 3.0);
static unsigned char wrapped = 300;
static long folded = (1L << 40) - 1 + sizeof(struct rec) * 2;
static _Bool truth = 0.5;

static int *elem = &table[3];
static int *elem2 = table + 5;
static int *member = &target.arr[2];
static double *dmember = &target.b;
static const char *lit = "literal" + 3;
static int (*fn)(void) = main;
static int (*fn2)(void) = &main;
static void *null = 0;
static char *null2 = (char *)0;
static long addr_diff = &table[7] - &table[2];
static unsigned long offset = (unsigned long)&((struct rec *)0)->arr;
static int cond = sizeof(int) == 4 ? 1 : 2;

int main(void)
{
    CHECK(inf > 1e308 && inf == inf * 2);
    CHECK(inff > 3e38f && inff == inff * 2);
    CHECK(neg_inf < -1e308);
    CHECK(nan_f != nan_f);
    CHECK(div_inf == inf);
    CHECK(big_ld > 1e300L && big_ld == big_ld && big_ld != big_ld * 2);

    double one = 1.0, three = 3.0;
    float onef = 1.0f, threef = 3.0f;
    CHECK(third == one / three);
    CHECK(third_f == onef / threef);
    double a = 0.1, b = 0.2;
    CHECK(sum == a + b && sum != 0.3);
    float af = 0.1f, bf = 0.2f;
    CHECK(sum_f == af + bf);
    CHECK(from_int == 9007199254740992.0);
    CHECK(from_double == 7);
    CHECK(wrapped == 44);
    CHECK(folded == (1L << 40) - 1 + (long)sizeof(struct rec) * 2);
    CHECK(truth == 1);

    CHECK(elem == &table[3] && elem2 == &table[5]);
    CHECK(member == &target.arr[2] && dmember == &target.b);
    CHECK(lit[0] == 'e' && lit[4] == 0);
    CHECK(fn == main && fn2 == main);
    CHECK(null == 0 && null2 == 0);
    CHECK(addr_diff == 5);
    CHECK(offset == (unsigned long)((char *)&target.arr - (char *)&target));
    CHECK(cond == 1);
    return failures != 0;
}
