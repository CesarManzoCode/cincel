/* Embedded freestanding headers (vault/CONTRACT.md, section 2.3). Everything
 * else comes from the installed glibc. Values are for x86-64 System V: LP64,
 * IEEE binary32/binary64 and the x87 80-bit long double.
 *
 * Each header is kept as an array of lines (joined on first use) so that no
 * single string literal exceeds the 4095 characters C11 guarantees. */
#include "cincel.h"

#include <string.h>

static const char *const stddef_h[] = {
    "/* stddef.h: embedded in cincel */",
    "#if !defined(__need_size_t) && !defined(__need_ptrdiff_t) && \\",
    "    !defined(__need_wchar_t) && !defined(__need_NULL) && \\",
    "    !defined(__need_wint_t) && !defined(__need_max_align_t)",
    "#define __CINCEL_STDDEF_ALL",
    "#endif",
    "",
    "#if defined(__CINCEL_STDDEF_ALL) || defined(__need_size_t)",
    "#ifndef __CINCEL_SIZE_T",
    "#define __CINCEL_SIZE_T",
    "typedef unsigned long size_t;",
    "#endif",
    "#endif",
    "",
    "#if defined(__CINCEL_STDDEF_ALL) || defined(__need_ptrdiff_t)",
    "#ifndef __CINCEL_PTRDIFF_T",
    "#define __CINCEL_PTRDIFF_T",
    "typedef long ptrdiff_t;",
    "#endif",
    "#endif",
    "",
    "#if defined(__CINCEL_STDDEF_ALL) || defined(__need_wchar_t)",
    "#ifndef __CINCEL_WCHAR_T",
    "#define __CINCEL_WCHAR_T",
    "typedef int wchar_t;",
    "#endif",
    "#endif",
    "",
    "#if defined(__need_wint_t)",
    "#ifndef _WINT_T",
    "#define _WINT_T 1",
    "typedef unsigned int wint_t;",
    "#endif",
    "#endif",
    "",
    "#if defined(__CINCEL_STDDEF_ALL) || defined(__need_NULL)",
    "#undef NULL",
    "#define NULL ((void *)0)",
    "#endif",
    "",
    "#if (defined(__CINCEL_STDDEF_ALL) && defined(__STDC_VERSION__) && \\",
    "     __STDC_VERSION__ >= 201112L) || defined(__need_max_align_t)",
    "#ifndef __CINCEL_MAX_ALIGN_T",
    "#define __CINCEL_MAX_ALIGN_T",
    "typedef struct {",
    "    long long __cincel_max_align_ll __attribute__((__aligned__(8)));",
    "    long double __cincel_max_align_ld __attribute__((__aligned__(16)));",
    "} max_align_t;",
    "#endif",
    "#endif",
    "",
    "#if defined(__CINCEL_STDDEF_ALL)",
    "#undef offsetof",
    "#define offsetof(type, member) __builtin_offsetof(type, member)",
    "#endif",
    "",
    "#undef __CINCEL_STDDEF_ALL",
    "#undef __need_size_t",
    "#undef __need_ptrdiff_t",
    "#undef __need_wchar_t",
    "#undef __need_wint_t",
    "#undef __need_NULL",
    "#undef __need_max_align_t",
    NULL,
};

/* glibc asks for `__gnuc_va_list` alone by defining `__need___va_list`, and
 * marks its own `va_list` typedef with `__va_list_defined`. */
static const char *const stdarg_h[] = {
    "/* stdarg.h: embedded in cincel */",
    "#ifndef __CINCEL_GNUC_VA_LIST",
    "#define __CINCEL_GNUC_VA_LIST",
    "typedef __builtin_va_list __gnuc_va_list;",
    "#endif",
    "",
    "#ifdef __need___va_list",
    "#undef __need___va_list",
    "#else",
    "#ifndef __CINCEL_STDARG_H",
    "#define __CINCEL_STDARG_H",
    "#ifndef __va_list_defined",
    "#define __va_list_defined",
    "typedef __gnuc_va_list va_list;",
    "#endif",
    "#define va_start(ap, last) __builtin_va_start(ap, last)",
    "#define va_arg(ap, type) __builtin_va_arg(ap, type)",
    "#define va_end(ap) __builtin_va_end(ap)",
    "#if !defined(__STRICT_ANSI__) || \\",
    "    (defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L)",
    "#define va_copy(dest, src) __builtin_va_copy(dest, src)",
    "#endif",
    "#define __va_copy(dest, src) __builtin_va_copy(dest, src)",
    "#endif",
    "#endif",
    NULL,
};

static const char *const stdbool_h[] = {
    "/* stdbool.h: embedded in cincel */",
    "#ifndef __CINCEL_STDBOOL_H",
    "#define __CINCEL_STDBOOL_H",
    "#define bool _Bool",
    "#define true 1",
    "#define false 0",
    "#define __bool_true_false_are_defined 1",
    "#endif",
    NULL,
};

static const char *const float_h[] = {
    "/* float.h: embedded in cincel */",
    "#ifndef __CINCEL_FLOAT_H",
    "#define __CINCEL_FLOAT_H",
    "",
    "#define FLT_RADIX 2",
    "#define FLT_ROUNDS 1",
    "",
    "#define FLT_MANT_DIG 24",
    "#define DBL_MANT_DIG 53",
    "#define LDBL_MANT_DIG 64",
    "",
    "#define FLT_DIG 6",
    "#define DBL_DIG 15",
    "#define LDBL_DIG 18",
    "",
    "#define FLT_MIN_EXP (-125)",
    "#define DBL_MIN_EXP (-1021)",
    "#define LDBL_MIN_EXP (-16381)",
    "",
    "#define FLT_MIN_10_EXP (-37)",
    "#define DBL_MIN_10_EXP (-307)",
    "#define LDBL_MIN_10_EXP (-4931)",
    "",
    "#define FLT_MAX_EXP 128",
    "#define DBL_MAX_EXP 1024",
    "#define LDBL_MAX_EXP 16384",
    "",
    "#define FLT_MAX_10_EXP 38",
    "#define DBL_MAX_10_EXP 308",
    "#define LDBL_MAX_10_EXP 4932",
    "",
    "#define FLT_MAX 3.40282346638528859811704183484516925e+38F",
    "#define DBL_MAX 1.79769313486231570814527423731704357e+308",
    "#define LDBL_MAX 1.18973149535723176502126385303097021e+4932L",
    "",
    "#define FLT_EPSILON 1.19209289550781250000000000000000000e-7F",
    "#define DBL_EPSILON 2.22044604925031308084726333618164062e-16",
    "#define LDBL_EPSILON 1.08420217248550443400745280086994171e-19L",
    "",
    "#define FLT_MIN 1.17549435082228750796873653722224568e-38F",
    "#define DBL_MIN 2.22507385850720138309023271733240406e-308",
    "#define LDBL_MIN 3.36210314311209350626267781732175260e-4932L",
    "",
    "#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L",
    "#define FLT_EVAL_METHOD 0",
    "#define DECIMAL_DIG 21",
    "#endif",
    "",
    "#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L",
    "#define FLT_DECIMAL_DIG 9",
    "#define DBL_DECIMAL_DIG 17",
    "#define LDBL_DECIMAL_DIG 21",
    "#define FLT_HAS_SUBNORM 1",
    "#define DBL_HAS_SUBNORM 1",
    "#define LDBL_HAS_SUBNORM 1",
    "#define FLT_TRUE_MIN 1.40129846432481707092372958328991613e-45F",
    "#define DBL_TRUE_MIN 4.94065645841246544176568792868221372e-324",
    "#define LDBL_TRUE_MIN 3.64519953188247460252840593361941982e-4951L",
    "#endif",
    "",
    "#endif",
    NULL,
};

static const char *const stdalign_h[] = {
    "/* stdalign.h: embedded in cincel */",
    "#ifndef __CINCEL_STDALIGN_H",
    "#define __CINCEL_STDALIGN_H",
    "#define alignas _Alignas",
    "#define alignof _Alignof",
    "#define __alignas_is_defined 1",
    "#define __alignof_is_defined 1",
    "#endif",
    NULL,
};

static const char *const stdnoreturn_h[] = {
    "/* stdnoreturn.h: embedded in cincel */",
    "#ifndef __CINCEL_STDNORETURN_H",
    "#define __CINCEL_STDNORETURN_H",
    "#define noreturn _Noreturn",
    "#endif",
    NULL,
};

static const char *const iso646_h[] = {
    "/* iso646.h: embedded in cincel */",
    "#ifndef __CINCEL_ISO646_H",
    "#define __CINCEL_ISO646_H",
    "#define and &&",
    "#define and_eq &=",
    "#define bitand &",
    "#define bitor |",
    "#define compl ~",
    "#define not !",
    "#define not_eq !=",
    "#define or ||",
    "#define or_eq |=",
    "#define xor ^",
    "#define xor_eq ^=",
    "#endif",
    NULL,
};

typedef struct BuiltinHeader {
    const char *name;
    const char *const *lines;
    char *text; /* joined on first use */
    size_t len;
} BuiltinHeader;

static BuiltinHeader builtin_headers[] = {
    {"stddef.h", stddef_h, NULL, 0},
    {"stdarg.h", stdarg_h, NULL, 0},
    {"stdbool.h", stdbool_h, NULL, 0},
    {"float.h", float_h, NULL, 0},
    {"stdalign.h", stdalign_h, NULL, 0},
    {"stdnoreturn.h", stdnoreturn_h, NULL, 0},
    {"iso646.h", iso646_h, NULL, 0},
};

const char *builtin_header(const char *name, size_t *len)
{
    for (size_t i = 0; i < sizeof builtin_headers / sizeof builtin_headers[0]; i++) {
        BuiltinHeader *h = &builtin_headers[i];
        if (strcmp(h->name, name) != 0)
            continue;
        if (!h->text) {
            StrBuf sb = {0};
            for (const char *const *line = h->lines; *line; line++) {
                sb_puts(&sb, *line);
                sb_putc(&sb, '\n');
            }
            h->len = sb.len;
            h->text = sb_take(&sb);
        }
        if (len)
            *len = h->len;
        return h->text;
    }
    return NULL;
}
