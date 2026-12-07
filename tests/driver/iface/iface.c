/* Fixed input of scripts/cc-interface.sh: needs -I include, -D GREETING,
   -D REMOVED followed by -U REMOVED, and -std=c11. */
#include <stdio.h>
#include <iface.h>

#ifndef GREETING
#error "GREETING must come from -D"
#endif
#ifdef REMOVED
#error "REMOVED must be removed by -U"
#endif
#if __STDC_VERSION__ != 201112L
#error "-std=c11 must set __STDC_VERSION__ to 201112L"
#endif

#pragma iface keep

int main(void)
{
    printf("%s %d\n", GREETING, iface_twice(IFACE_VALUE));
    return 0;
}
