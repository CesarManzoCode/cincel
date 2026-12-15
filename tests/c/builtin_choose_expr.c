/* __builtin_choose_expr(c, a, b) (CONTRACT 2.6): c is an integer constant
 * expression; the result is a or b itself, with its own type, value
 * category and constness, and the other operand is not evaluated. */
int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

#define SAME(a, b) __builtin_types_compatible_p(__typeof__(a), b)

static int calls;
static int f(void) { return ++calls; }
static double g(void) { calls += 10; return 2.5; }

/* Type-generic dispatch without _Generic. */
#define ABS(x) __builtin_choose_expr(SAME(x, double), \
                                     ((x) < 0 ? -(x) : (x)), \
                                     __builtin_choose_expr(SAME(x, int), ((x) < 0 ? -(x) : (x)), (void)0))

_Static_assert(__builtin_choose_expr(1, 2, 3.0) == 2, "constant result");
_Static_assert(sizeof(__builtin_choose_expr(0, (char)1, (short)2)) == 2, "type of the chosen");
static int folded[__builtin_choose_expr(sizeof(int) == 4, 4, 8)];

int main(void)
{
    _Static_assert(sizeof folded == 4 * sizeof(int), "array size");
    _Static_assert(SAME(__builtin_choose_expr(1, 1, 1.0), int), "int chosen");
    _Static_assert(SAME(__builtin_choose_expr(0, 1, 1.0), double), "double chosen");

    calls = 0;
    int r = __builtin_choose_expr(1, f(), g());
    CHECK(r == 1 && calls == 1);
    double d = __builtin_choose_expr(0, f(), g());
    CHECK(d == 2.5 && calls == 11);

    /* An lvalue stays an lvalue. */
    int a = 1, b = 2;
    __builtin_choose_expr(0, a, b) = 5;
    CHECK(a == 1 && b == 5);
    int *p = &__builtin_choose_expr(1, a, b);
    CHECK(p == &a);

    /* void as the unchosen operand. */
    __builtin_choose_expr(1, (void)0, 3.0);
    CHECK(ABS(-3) == 3 && ABS(-1.5) == 1.5);
    return failures != 0;
}
