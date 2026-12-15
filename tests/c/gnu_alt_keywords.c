/* Alternative keywords with underscores (CONTRACT 2.1): __inline__,
 * __inline, __restrict__, __restrict, __volatile__, __volatile, __const__,
 * __const, __signed__, __signed, __alignof__, __alignof, __typeof__ and
 * __typeof, which keep their meaning in every -std mode. */
int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

#define SAME(a, b) __builtin_types_compatible_p(a, b)

static __inline__ int twice(int x) { return 2 * x; }
static __inline int thrice(int x) { return 3 * x; }

static void copy(int *__restrict__ d, const int *__restrict s, int n)
{
    for (int i = 0; i < n; i++)
        d[i] = s[i];
}

int main(void)
{
    CHECK(twice(4) == 8 && thrice(4) == 12);

    int src[3] = {1, 2, 3}, dst[3];
    copy(dst, src, 3);
    CHECK(dst[0] == 1 && dst[2] == 3);

    __volatile__ int v1 = 1;
    __volatile int v2 = 2;
    _Static_assert(SAME(__typeof__(v1), volatile int), "__volatile__");
    _Static_assert(SAME(__typeof(v2), volatile int), "__volatile");
    CHECK(v1 + v2 == 3);

    __const__ int c1 = 4;
    __const int c2 = 5;
    _Static_assert(SAME(__typeof__(c1), const int), "__const__");
    _Static_assert(SAME(__typeof__(c2), const int), "__const");
    CHECK(c1 + c2 == 9);

    __signed__ char sc = -1;
    __signed short ss = -2;
    _Static_assert(SAME(__typeof__(sc), signed char), "__signed__ char");
    _Static_assert(SAME(__typeof__(ss), short), "__signed short");
    CHECK(sc + ss == -3);

    _Static_assert(__alignof__(double) == 8 && __alignof(int) == 4, "__alignof__");
    CHECK(__alignof__(v1) == 4);

    __typeof__(twice) *f = twice;
    CHECK(f(5) == 10);
    return failures != 0;
}
