/* Floating builtins of CONTRACT 2.6: fabs, fabsf, fabsl, copysign,
 * huge_val, huge_valf, huge_vall, inf, inff, infl, nan, nanf, nanl, isnan,
 * isinf and signbit, in constant expressions and at run time, for float,
 * double and long double. */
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

_Static_assert(SAME(__builtin_huge_valf(), float) && SAME(__builtin_inff(), float), "float");
_Static_assert(SAME(__builtin_huge_val(), double) && SAME(__builtin_nan(""), double), "double");
_Static_assert(SAME(__builtin_infl(), long double) && SAME(__builtin_nanl(""), long double),
               "long double");
_Static_assert(SAME(__builtin_fabsf(1.0f), float) && SAME(__builtin_fabsl(1.0L), long double),
               "fabs types");

static const double inf_d = __builtin_inf();
static const float nan_f = __builtin_nanf("");
static const long double big_l = __builtin_huge_vall();

int main(void)
{
    volatile double d = -2.5, zero = 0.0, nzero = -0.0;
    volatile float f = -1.25f;
    volatile long double ld = -3.75L;

    CHECK(__builtin_fabs(d) == 2.5 && __builtin_fabsf(f) == 1.25f && __builtin_fabsl(ld) == 3.75L);
    CHECK(!__builtin_signbit(__builtin_fabs(nzero)));
    CHECK(__builtin_copysign(3.0, d) == -3.0 && __builtin_copysign(-3.0, zero) == 3.0);
    CHECK(__builtin_signbit(__builtin_copysign(0.0, nzero)));

    CHECK(inf_d > 1e308 && __builtin_isinf(inf_d) && !__builtin_isnan(inf_d));
    CHECK(__builtin_huge_val() == __builtin_inf());
    CHECK(__builtin_huge_valf() == __builtin_inff());
    CHECK(__builtin_huge_vall() == __builtin_infl() && __builtin_isinf(big_l));
    CHECK(__builtin_isinf(-__builtin_inf()) && __builtin_signbit(-__builtin_inf()));

    CHECK(nan_f != nan_f && __builtin_isnan(nan_f));
    volatile double n = __builtin_nan("");
    volatile long double nl = __builtin_nanl("");
    CHECK(__builtin_isnan(n) && __builtin_isnan(nl) && !__builtin_isinf(n));
    CHECK(!__builtin_isnan(d) && !__builtin_isinf(d) && !__builtin_isnan(f));
    CHECK(__builtin_isnan(zero / zero));
    CHECK(__builtin_isinf(1.0 / zero) && __builtin_isinf(-1.0f / (float)zero));

    CHECK(__builtin_signbit(d) && __builtin_signbit(f) && __builtin_signbit(ld));
    CHECK(__builtin_signbit(nzero) && !__builtin_signbit(zero));
    CHECK(!__builtin_signbit(n));
    return failures != 0;
}
