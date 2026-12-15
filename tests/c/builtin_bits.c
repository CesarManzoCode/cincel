/* __builtin_clz, ctz, popcount, ffs (and their l and ll variants) and
 * bswap16/32/64 (CONTRACT 2.6) at the edges of each width, on constants
 * (folded) and on run-time values, with the result types of gcc. */
int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

#define SAME(a, b) __builtin_types_compatible_p(__typeof__(a), b)

_Static_assert(__builtin_clz(0xffffffffu) == 0 && __builtin_clz(1u) == 31, "clz");
_Static_assert(__builtin_clzl(1ul) == 63 && __builtin_clzll(~0ull) == 0, "clzl");
_Static_assert(__builtin_ctz(0x80000000u) == 31 && __builtin_ctzll(1ull << 63) == 63, "ctz");
_Static_assert(__builtin_popcount(0u) == 0 && __builtin_popcountl(~0ul) == 64, "popcount");
_Static_assert(__builtin_ffsl(0) == 0 && __builtin_ffsl(-0x7fffffffffffffffl - 1) == 64, "ffsl");
_Static_assert(__builtin_ffs(-2147483647 - 1) == 32, "ffs of INT_MIN");
_Static_assert(__builtin_bswap16(0xff00) == 0x00ff, "bswap16");
_Static_assert(__builtin_bswap64(0xff) == 0xff00000000000000ull, "bswap64");

int main(void)
{
    _Static_assert(SAME(__builtin_clz(1u), int) && SAME(__builtin_clzll(1ull), int), "int");
    _Static_assert(SAME(__builtin_popcountl(1ul), int) && SAME(__builtin_ffsll(1ll), int), "int");
    _Static_assert(SAME(__builtin_bswap16(1), unsigned short), "bswap16 type");
    _Static_assert(SAME(__builtin_bswap32(1), unsigned int), "bswap32 type");
    _Static_assert(SAME(__builtin_bswap64(1), unsigned long), "bswap64 type");

    volatile unsigned u;
    volatile unsigned long ul;
    volatile unsigned long long ull;
    volatile int i;
    volatile long l;
    volatile long long ll;

    for (int k = 0; k < 32; k++) {
        u = 1u << k;
        CHECK(__builtin_clz(u) == 31 - k);
        CHECK(__builtin_ctz(u) == k);
        CHECK(__builtin_popcount(u) == 1);
        CHECK(__builtin_ffs((int)u) == k + 1);
        u = ~0u >> k;
        CHECK(__builtin_clz(u) == k && __builtin_popcount(u) == 32 - k);
    }
    for (int k = 0; k < 64; k++) {
        ul = 1ul << k;
        ull = 1ull << k;
        CHECK(__builtin_clzl(ul) == 63 - k && __builtin_clzll(ull) == 63 - k);
        CHECK(__builtin_ctzl(ul) == k && __builtin_ctzll(ull) == k);
        CHECK(__builtin_popcountl(ul) == 1 && __builtin_popcountll(ull) == 1);
        l = (long)ul;
        ll = (long long)ull;
        CHECK(__builtin_ffsl(l) == k + 1 && __builtin_ffsll(ll) == k + 1);
        ul = ~0ul << k;
        CHECK(__builtin_ctzl(ul) == k && __builtin_popcountl(ul) == 64 - k);
    }

    /* Arguments are converted to the parameter type first. */
    i = -1;
    CHECK(__builtin_popcount(i) == 32);
    CHECK(__builtin_clz(i) == 0);
    CHECK(__builtin_popcountll(i) == 64);
    i = 0;
    CHECK(__builtin_ffs(i) == 0);
    l = 0;
    CHECK(__builtin_ffsl(l) == 0 && __builtin_ffsll(l) == 0);
    u = 0x5555aaaa;
    CHECK(__builtin_popcount(u) == 16);
    ull = 0x8000000000000001ull;
    CHECK(__builtin_popcountll(ull) == 2 && __builtin_clzll(ull) == 0 && __builtin_ctzll(ull) == 0);
    /* A wider argument is truncated to the parameter type. */
    ul = 0x100000000ul;
    CHECK(__builtin_popcount(ul) == 0);

    volatile unsigned short us = 0x0102;
    CHECK(__builtin_bswap16(us) == 0x0201);
    u = 0xdeadbeef;
    CHECK(__builtin_bswap32(u) == 0xefbeadde);
    CHECK(__builtin_bswap32(__builtin_bswap32(u)) == u);
    ul = 0x0123456789abcdeful;
    CHECK(__builtin_bswap64(ul) == 0xefcdab8967452301ul);
    /* bswap16 of a negative int: only the low 16 bits count. */
    i = -2;
    CHECK(__builtin_bswap16(i) == 0xfeff);
    return failures != 0;
}
