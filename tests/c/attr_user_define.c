/* A program's own `#define __attribute__(x)` (common in portable code for
 * compilers other than gcc) still applies: only the definitions made by
 * system headers are ignored (see attr_after_glibc.c). */
#include <stdio.h>

#define __attribute__(x)

struct __attribute__((packed)) s { char c; int i; };
_Static_assert(sizeof(struct s) == 8, "the attribute was defined away");

int main(void)
{
    struct s v = {1, 2};
    return v.c + v.i != 3;
}
