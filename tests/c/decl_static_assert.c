/* _Static_assert at file scope, in blocks and among struct members
 * (C11 6.7.10). */
#include <stddef.h>

_Static_assert(1, "file scope");
_Static_assert(sizeof(int) == 4, "concatenated " "message");

struct with_assert {
    int a;
    _Static_assert(sizeof(int) == 4, "in a member list");
    char b;
};
_Static_assert(offsetof(struct with_assert, b) == 4, "the assertion is not a member");

int main(void)
{
    _Static_assert(1 + 1 == 2, "block scope");
    return 0;
}
