/* The comparison builtins of <math.h> (__builtin_isgreater, isless,
 * islessgreater, isunordered, ...), __builtin_classify_type and
 * __builtin_{add,sub,mul}_overflow_p, as gcc.c-torture uses them. */
int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

struct s { int a; float f; unsigned bits : 3; };
union u { int a; double d; };
enum e { E0 };

static int calls;
static double next(double x)
{
    calls++;
    return x;
}

int main(void)
{
    volatile double one = 1.0, two = 2.0;
    double nan = __builtin_nan("");
    CHECK(__builtin_isgreater(two, one) && !__builtin_isgreater(one, two));
    CHECK(__builtin_isgreaterequal(one, one) && __builtin_isless(one, two));
    CHECK(__builtin_islessequal(one, 1) && !__builtin_islessequal(two, one));
    CHECK(__builtin_islessgreater(one, two) && !__builtin_islessgreater(one, one));
    CHECK(!__builtin_isgreater(nan, one) && !__builtin_isless(nan, one));
    CHECK(!__builtin_islessgreater(nan, one) && __builtin_isunordered(nan, one));
    CHECK(!__builtin_isunordered(one, two) && __builtin_isunordered(one, nan));
    CHECK(__builtin_iseqsig(one, 1.0f) && !__builtin_iseqsig(one, two));

    calls = 0;
    CHECK(__builtin_isunordered(next(one), next(two)) == 0 && calls == 2);
    calls = 0;
    CHECK(__builtin_islessgreater(next(one), next(two)) && calls == 2);

    struct s sv = {0, 0, 0};
    union u uv = {0};
    int arr[3];
    CHECK(__builtin_classify_type(1) == 1 && __builtin_classify_type('c') == 1);
    CHECK(__builtin_classify_type(1.0) == 8 && __builtin_classify_type(sv.f) == 8);
    CHECK(__builtin_classify_type(sv.bits) == 1 && __builtin_classify_type(arr) == 5);
    CHECK(__builtin_classify_type(&sv) == 5 && __builtin_classify_type(main) == 5);
    CHECK(__builtin_classify_type(sv) == 12 && __builtin_classify_type(uv) == 13);
    CHECK(__builtin_classify_type((enum e)0) == 3 && __builtin_classify_type((_Bool)1) == 4);
    calls = 0;
    CHECK(__builtin_classify_type(next(1.0)) == 8 && calls == 0);

    volatile int big = 0x7fffffff, small = 3;
    CHECK(__builtin_add_overflow_p(big, 1, 0) && !__builtin_add_overflow_p(small, 1, 0));
    CHECK(__builtin_sub_overflow_p(0, 1, 0u) && !__builtin_sub_overflow_p(small, 1, 0u));
    CHECK(__builtin_mul_overflow_p(small, 100, (signed char)0));
    CHECK(!__builtin_mul_overflow_p(small, 40, (signed char)0));
    CHECK(__builtin_mul_overflow_p(big, 2, 0l) == 0);
    return failures != 0;
}
