/* The type and limit macros that gcc and clang predefine, beyond the list
 * of CONTRACT 2.2: the glibc 2.44 headers name __SIZE_TYPE__ (openat2 in
 * <bits/fcntl-linux.h> with _GNU_SOURCE, <glob.h>), and gcc.c-torture uses
 * the rest. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <float.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

#define SAME(a, b) __builtin_types_compatible_p(a, b)

_Static_assert(SAME(__SIZE_TYPE__, size_t), "size_t");
_Static_assert(SAME(__PTRDIFF_TYPE__, ptrdiff_t), "ptrdiff_t");
_Static_assert(SAME(__WCHAR_TYPE__, wchar_t), "wchar_t");
_Static_assert(SAME(__WINT_TYPE__, wint_t), "wint_t");
_Static_assert(SAME(__INTMAX_TYPE__, intmax_t), "intmax_t");
_Static_assert(SAME(__UINTMAX_TYPE__, uintmax_t), "uintmax_t");
_Static_assert(SAME(__INTPTR_TYPE__, intptr_t), "intptr_t");
_Static_assert(SAME(__UINTPTR_TYPE__, uintptr_t), "uintptr_t");
_Static_assert(SAME(__INT8_TYPE__, int8_t) && SAME(__UINT8_TYPE__, uint8_t), "8 bits");
_Static_assert(SAME(__INT16_TYPE__, int16_t) && SAME(__UINT16_TYPE__, uint16_t), "16 bits");
_Static_assert(SAME(__INT32_TYPE__, int32_t) && SAME(__UINT32_TYPE__, uint32_t), "32 bits");
_Static_assert(SAME(__INT64_TYPE__, int64_t) && SAME(__UINT64_TYPE__, uint64_t), "64 bits");
_Static_assert(__SCHAR_MAX__ == SCHAR_MAX && __SHRT_MAX__ == SHRT_MAX, "char, short");
_Static_assert(__INT_MAX__ == INT_MAX && __LONG_MAX__ == LONG_MAX, "int, long");
_Static_assert(__LONG_LONG_MAX__ == LLONG_MAX && __SIZE_MAX__ == SIZE_MAX, "llong, size");
_Static_assert(__WCHAR_MAX__ == WCHAR_MAX && __WCHAR_MIN__ == WCHAR_MIN, "wchar");
_Static_assert(__INTPTR_MAX__ == INTPTR_MAX && __UINTMAX_MAX__ == UINTMAX_MAX, "intptr");
_Static_assert(__DBL_MANT_DIG__ == DBL_MANT_DIG && __LDBL_MAX_EXP__ == LDBL_MAX_EXP, "float");

#if __INT_MAX__ != 2147483647 || __SIZE_MAX__ != 18446744073709551615u
#error "the limits must work in #if"
#endif

/* openat2 is declared with __SIZE_TYPE__ when _GNU_SOURCE is defined. */
static int (*use_openat2)(int, const char *, const struct open_how *, size_t) = openat2;

int main(void)
{
    CHECK(use_openat2 != NULL);
    CHECK(__FLT_MAX__ == FLT_MAX && __FLT_MIN__ == FLT_MIN && __FLT_EPSILON__ == FLT_EPSILON);
    CHECK(__DBL_MAX__ == DBL_MAX && __DBL_MIN__ == DBL_MIN && __DBL_EPSILON__ == DBL_EPSILON);
    CHECK(__LDBL_MAX__ == LDBL_MAX && __LDBL_MIN__ == LDBL_MIN);
    CHECK(__DBL_DENORM_MIN__ == DBL_TRUE_MIN && __FLT_DENORM_MIN__ == FLT_TRUE_MIN);
    return failures != 0;
}
