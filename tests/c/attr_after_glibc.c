/* Without __GNUC__, the glibc's <sys/cdefs.h> defines __attribute__(xyz)
 * and __extension__ as nothing. cincel ignores those two definitions when
 * they come from a system header, so attributes keep their effect after
 * any glibc header: in the program and in the headers themselves (the
 * x86-64 struct epoll_event is packed, 12 bytes, as with gcc). */
#include <stdio.h>
#include <stdlib.h>
#include <sys/epoll.h>
#include <stddef.h>

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

_Static_assert(sizeof(struct epoll_event) == 12, "epoll_event is packed");
_Static_assert(offsetof(struct epoll_event, data) == 4, "epoll_event data");

struct __attribute__((packed)) mine { char c; int i; };
_Static_assert(sizeof(struct mine) == 5, "packed after the glibc headers");

__extension__ typedef long long ext_ll;
static int ready;
__attribute__((constructor)) static void init(void) { ready = 1; }

int main(void)
{
    ext_ll v = __extension__ 3;
    CHECK(ready && v == 3);
    struct epoll_event ev;
    ev.events = EPOLLIN;
    ev.data.u64 = 0x0102030405060708ull;
    CHECK(ev.data.u64 == 0x0102030405060708ull && ev.events == EPOLLIN);
    return failures != 0;
}
