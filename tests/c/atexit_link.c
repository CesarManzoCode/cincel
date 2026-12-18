/* A program that calls atexit links and its handlers run in reverse order
 * at exit. glibc keeps atexit in libc_nonshared.a, which needs the hidden
 * __dso_handle of crtbegin.o; cincel does not link crtbegin.o (CONTRACT
 * 2.3), so the unit that uses atexit defines a weak __dso_handle (the
 * sqlite3 shell of section 6 calls atexit). */
#include <stdio.h>
#include <stdlib.h>

static void first(void) { puts("first registered, last run"); }
static void second(void) { puts("second registered, first run"); }

int main(void)
{
    if (atexit(first) != 0 || atexit(second) != 0)
        return 1;
    puts("main returns");
    return 0;
}
