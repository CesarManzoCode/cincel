/* testfixture is compiled with $TCL_INCLUDE_SPEC from tclConfig.sh, which is
 * -I/usr/include (tests/c/tcl_include_usr_include.flags). As with other cc
 * drivers, an -I that names a system directory is ignored and the directory
 * keeps its place and its system status. If /usr/include were searched as
 * a user directory, <sys/cdefs.h> would be a user header: its
 * `#define __attribute__(xyz)` (made for compilers without __GNUC__) would
 * stand and erase the packed attribute of struct epoll_event, and the
 * embedded <stddef.h> would come after the glibc directory. */
#include <stddef.h>
#include <stdio.h>
#include <sys/epoll.h>

struct after_headers {
    char c;
    int i;
} __attribute__((packed));

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

int main(void)
{
    /* x86-64 glibc declares struct epoll_event packed: 4 + 8 bytes. */
    CHECK(sizeof(struct epoll_event) == 12);
    CHECK(offsetof(struct epoll_event, data) == 4);
    /* The program's own attributes after the system headers still act. */
    CHECK(sizeof(struct after_headers) == 5);
    CHECK(sizeof(max_align_t) >= 16);
    return failures != 0;
}
