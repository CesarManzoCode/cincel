/* __builtin_parity and __builtin_clrsb (and their l and ll variants), as
 * gcc.c-torture uses them: folded on constants and computed at run time,
 * each argument evaluated once. */
int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

_Static_assert(__builtin_parity(0u) == 0 && __builtin_parity(7u) == 1, "parity");
_Static_assert(__builtin_parityl(3ul << 62) == 0 && __builtin_parityll(1ull << 63) == 1, "parityl");
_Static_assert(__builtin_clrsb(0) == 31 && __builtin_clrsb(-1) == 31, "clrsb of 0 and -1");
_Static_assert(__builtin_clrsb(1) == 30 && __builtin_clrsb(-2) == 30, "clrsb of 1 and -2");
_Static_assert(__builtin_clrsbl(0x4000000000000000l) == 0, "clrsbl");
_Static_assert(__builtin_clrsbll(-1ll) == 63, "clrsbll");

static int naive_clrsb(long long x, int w)
{
    int sign = (int)((unsigned long long)x >> (w - 1)) & 1;
    int n = 0;
    for (int i = w - 2; i >= 0 && (int)(((unsigned long long)x >> i) & 1) == sign; i--)
        n++;
    return n;
}

int main(void)
{
    volatile int vi[] = {0, 1, -1, 2, -2, 0x12345678, -0x12345678, 0x7fffffff, -2147483647 - 1};
    for (unsigned k = 0; k < sizeof vi / sizeof vi[0]; k++) {
        int x = vi[k];
        CHECK(__builtin_clrsb(x) == naive_clrsb(x, 32));
        CHECK(__builtin_clrsbll(x) == naive_clrsb(x, 64));
        unsigned u = (unsigned)x;
        CHECK(__builtin_parity(u) == (__builtin_popcount(u) & 1));
        CHECK(__builtin_parityll((unsigned long long)x) ==
              (__builtin_popcountll((unsigned long long)x) & 1));
    }
    volatile long big = 0x00ff00ff00ff00ffl;
    CHECK(__builtin_clrsbl(big) == 7);
    CHECK(__builtin_parityl((unsigned long)big) == 0);

    int i = 5;
    CHECK(__builtin_clrsb(i++) == 28 && i == 6);
    CHECK(__builtin_parity((unsigned)i++) == 0 && i == 7);
    return failures != 0;
}
