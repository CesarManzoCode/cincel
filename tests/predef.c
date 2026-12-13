/* Prints `NAME VALUE` for each predefined macro checked by the contract
 * (vault/CONTRACT.md, section 2.2), or `NAME undefined`. */
#include <stdio.h>

#define STR_(x) #x
#define STR(x) STR_(x)

int main(void)
{
#ifdef __STDC__
    puts("__STDC__ " STR(__STDC__));
#else
    puts("__STDC__ undefined");
#endif
#ifdef __STDC_VERSION__
    puts("__STDC_VERSION__ " STR(__STDC_VERSION__));
#else
    puts("__STDC_VERSION__ undefined");
#endif
#ifdef __STDC_HOSTED__
    puts("__STDC_HOSTED__ " STR(__STDC_HOSTED__));
#else
    puts("__STDC_HOSTED__ undefined");
#endif
#ifdef __STDC_NO_ATOMICS__
    puts("__STDC_NO_ATOMICS__ " STR(__STDC_NO_ATOMICS__));
#else
    puts("__STDC_NO_ATOMICS__ undefined");
#endif
#ifdef __STDC_NO_COMPLEX__
    puts("__STDC_NO_COMPLEX__ " STR(__STDC_NO_COMPLEX__));
#else
    puts("__STDC_NO_COMPLEX__ undefined");
#endif
#ifdef __STDC_NO_THREADS__
    puts("__STDC_NO_THREADS__ " STR(__STDC_NO_THREADS__));
#else
    puts("__STDC_NO_THREADS__ undefined");
#endif
#ifdef __STDC_NO_VLA__
    puts("__STDC_NO_VLA__ " STR(__STDC_NO_VLA__));
#else
    puts("__STDC_NO_VLA__ undefined");
#endif
    return 0;
}
