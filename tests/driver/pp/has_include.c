#if __has_include(<stdio.h>)
has_stdio
#endif
#if __has_include("once.h")
has_once
#endif
#if !__has_include(<cincel_no_such_header.h>) && !__has_include("cincel_no_such_header.h")
no_missing
#endif
#ifdef __has_include
defined_has_include
#endif
#if defined(__has_include) && defined __has_include_next
defined_both
#endif
#define HDR <stddef.h>
#if __has_include(HDR)
has_macro_form
#endif
#define QHDR "once.h"
#if __has_include(QHDR)
has_quoted_macro_form
#endif
#if __has_include(<stdbool.h>) && __has_include(<iso646.h>)
has_embedded
#endif
