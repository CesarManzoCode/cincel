/* __builtin_alloca and alloca (CONTRACT 2.6): memory in the frame of the
 * caller, aligned to 16 bytes, valid until the function returns, distinct
 * for each call (also in loops), and released on return. */
#include <alloca.h>
#include <stdint.h>
#include <string.h>

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static int sum_with_buffer(int n)
{
    int *buf = __builtin_alloca(n * sizeof(int));
    for (int i = 0; i < n; i++)
        buf[i] = i;
    int s = 0;
    for (int i = 0; i < n; i++)
        s += buf[i];
    return s;
}

static uintptr_t frame_low(int n)
{
    char *p = __builtin_alloca(n);
    memset(p, 0xaa, n);
    return (uintptr_t)p;
}

static int many_args(int a, int b, int c, int d, int e, int f, int g, int h)
{
    return a + b + c + d + e + f + g + h;
}

int main(void)
{
    CHECK(sum_with_buffer(100) == 4950);

    char *blocks[8];
    for (int i = 0; i < 8; i++) {
        blocks[i] = __builtin_alloca(i + 1);
        CHECK(((uintptr_t)blocks[i] & 15) == 0);
        memset(blocks[i], 'a' + i, i + 1);
    }
    for (int i = 0; i < 8; i++) {
        CHECK(blocks[i][i] == 'a' + i);
        for (int j = i + 1; j < 8; j++)
            CHECK(blocks[i] != blocks[j]);
    }

    /* Released on return: repeated calls do not grow the stack. */
    uintptr_t first = frame_low(4096);
    for (int i = 0; i < 1000; i++)
        CHECK(frame_low(4096) == first);

    /* Calls with arguments on the stack after an alloca. */
    char *z = alloca(33);
    z[32] = 7;
    CHECK(many_args(1, 2, 3, 4, 5, 6, 7, z[32]) == 35);

    /* A zero-sized request is valid. */
    void *empty = __builtin_alloca(0);
    (void)empty;
    CHECK(sum_with_buffer(3) == 3);
    return failures != 0;
}
