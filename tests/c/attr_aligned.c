/* __attribute__((aligned)) (CONTRACT 2.1) on types, members, variables of
 * every storage duration and functions; `aligned` alone means the largest
 * alignment of the target (16). */
#include <stddef.h>
#include <stdint.h>

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

#define ALIGNED_TO(p, n) (((uintptr_t)(p) & ((n) - 1)) == 0)

struct __attribute__((aligned(32))) big { char c; };
_Static_assert(sizeof(struct big) == 32 && _Alignof(struct big) == 32, "struct");

struct plain { char c; } __attribute__((aligned));
_Static_assert(_Alignof(struct plain) == 16, "default aligned");

struct member { char c; double d __attribute__((aligned(64))); };
_Static_assert(offsetof(struct member, d) == 64 && sizeof(struct member) == 128, "member");

typedef int int8a __attribute__((aligned(8)));
_Static_assert(_Alignof(int8a) == 8, "typedef");

/* aligned never lowers the alignment outside packed. */
struct keep { int i __attribute__((aligned(1))); };
_Static_assert(_Alignof(struct keep) == 4, "no decrease");

static char file_buf[3] __attribute__((aligned(256)));
int global_var __attribute__((aligned(128))) = 1;

__attribute__((aligned(64))) int aligned_fn(void) { return 5; }
static int aligned_static_fn(void) __attribute__((aligned(128)));
static int aligned_static_fn(void) { return 6; }

int main(void)
{
    static char local_static __attribute__((aligned(512)));
    char pad = 0;
    char local __attribute__((aligned(64))) = 1;
    struct big b[2];
    int8a arr[2];

    CHECK(ALIGNED_TO(file_buf, 256));
    CHECK(ALIGNED_TO(&global_var, 128));
    CHECK(ALIGNED_TO(&local_static, 512));
    CHECK(ALIGNED_TO(&local, 64));
    CHECK(ALIGNED_TO(&b[1], 32));
    CHECK(ALIGNED_TO(&arr[0], 8));
    CHECK((char *)&b[1] - (char *)&b[0] == 32);
    CHECK(ALIGNED_TO((void *)aligned_fn, 64));
    CHECK(ALIGNED_TO((void *)aligned_static_fn, 128));
    CHECK(aligned_fn() + aligned_static_fn() == 11);
    CHECK(pad + local == 1);
    return failures != 0;
}
