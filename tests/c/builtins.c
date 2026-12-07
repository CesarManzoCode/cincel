/* The builtins of CONTRACT 2.6 that c-testsuite 00214 showed missing: the
 * libc ones become calls to the libc function, the others are computed in
 * place, folded when their operands are constant (so they also work in
 * integer constant expressions) and lowered to straight-line code when not. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

/* Folded in constant expressions. */
_Static_assert(__builtin_bswap16(0x1234) == 0x3412, "bswap16");
_Static_assert(__builtin_bswap32(0x12345678u) == 0x78563412u, "bswap32");
_Static_assert(__builtin_bswap64(0x0102030405060708ull) == 0x0807060504030201ull, "bswap64");
_Static_assert(__builtin_clz(1u) == 31, "clz");
_Static_assert(__builtin_clzll(1ull) == 63, "clzll");
_Static_assert(__builtin_ctz(8u) == 3, "ctz");
_Static_assert(__builtin_ctzl(1ul << 40) == 40, "ctzl");
_Static_assert(__builtin_popcount(0xffu) == 8, "popcount");
_Static_assert(__builtin_popcountll(~0ull) == 64, "popcountll");
_Static_assert(__builtin_ffs(0) == 0 && __builtin_ffs(12) == 3, "ffs");
_Static_assert(__builtin_ffsll(1ll << 62) == 63, "ffsll");
_Static_assert(__builtin_expect(3, 1) == 3, "expect");
_Static_assert(__builtin_isnan(__builtin_nan("")), "isnan");
_Static_assert(__builtin_isinf(-__builtin_inf()), "isinf");
_Static_assert(__builtin_signbit(-0.0) && !__builtin_signbit(0.0), "signbit");
_Static_assert(sizeof(__builtin_bswap16(1)) == 2 && sizeof(__builtin_clz(1)) == sizeof(int),
               "result types");
_Static_assert(sizeof(__builtin_expect(1, 1)) == sizeof(long), "expect is long");

static double global_inf = __builtin_huge_val();
static float global_nanf = __builtin_nanf("");
static long double global_fabsl = __builtin_fabsl(-2.5L);

static int calls;
static int count(int v)
{
    calls++;
    return v;
}

int main(void)
{
    volatile unsigned short us = 0xabcd;
    volatile unsigned u = 0x80000001u;
    volatile unsigned long ul = 0x00f0000000000100ul;
    volatile unsigned long long ull = 0;
    volatile int i = -8;
    volatile long l = 0x100000000l;

    CHECK(__builtin_bswap16(us) == 0xcdab);
    CHECK(__builtin_bswap32(u) == 0x01000080u);
    CHECK(__builtin_bswap64(ul) == 0x000100000000f000ul);
    CHECK(__builtin_clz(u) == 0);
    CHECK(__builtin_clzl(ul) == 8);
    CHECK(__builtin_clzll(ull + 1) == 63);
    CHECK(__builtin_ctz(u) == 0);
    CHECK(__builtin_ctzl(ul) == 8);
    CHECK(__builtin_ctzll(ull + 0x8000000000000000ull) == 63);
    CHECK(__builtin_popcount(u) == 2);
    CHECK(__builtin_popcountl(ul) == 5);
    CHECK(__builtin_popcountll(ull) == 0);
    CHECK(__builtin_popcountll(ull - 1) == 64);
    CHECK(__builtin_ffs(i) == 4);
    CHECK(__builtin_ffs(i - i) == 0);
    CHECK(__builtin_ffsl(l) == 33);
    CHECK(__builtin_ffsll((long long)ull) == 0);

    CHECK(__builtin_expect(count(5), 5) == 5 && calls == 1);
    if (__builtin_expect(!!(u == 0), 0))
        failures++;

    volatile double d = -3.5, zero = 0.0, pos = 2.0;
    volatile float f = -1.25f;
    volatile long double ld = -7.0L;
    CHECK(__builtin_fabs(d) == 3.5);
    CHECK(__builtin_fabsf(f) == 1.25f);
    CHECK(__builtin_fabsl(ld) == 7.0L);
    CHECK(__builtin_fabs(-zero) == 0.0 && !__builtin_signbit(__builtin_fabs(-zero)));
    CHECK(__builtin_copysign(pos, d) == -2.0);
    CHECK(__builtin_copysign(d, pos) == 3.5);
    CHECK(__builtin_signbit(__builtin_copysign(zero, -1.0)));
    CHECK(__builtin_copysignf(f, 1.0f) == 1.25f);
    CHECK(__builtin_copysignl(ld, 1.0L) == 7.0L);
    CHECK(__builtin_signbit(d) && !__builtin_signbit(pos));
    CHECK(__builtin_signbit(f) && __builtin_signbit(ld));
    CHECK(__builtin_signbit(-zero));

    volatile double inf = __builtin_inf(), nan = __builtin_nan("");
    volatile float inff = __builtin_inff();
    volatile long double infl = __builtin_infl(), nanl = __builtin_nanl("0x5");
    CHECK(inf > 1e308 && inf == global_inf && inff > 3e38f && infl > 1e4000L);
    CHECK(__builtin_isinf(inf) && __builtin_isinf(-inf) && !__builtin_isinf(d));
    CHECK(__builtin_isinf(inff) && __builtin_isinf(infl) && !__builtin_isinf(nan));
    CHECK(__builtin_isnan(nan) && __builtin_isnan(nanl) && !__builtin_isnan(inf));
    CHECK(__builtin_isnan(global_nanf) && !__builtin_isnan(f));
    CHECK(__builtin_huge_valf() == inff && __builtin_huge_vall() == infl);
    CHECK(global_fabsl == 2.5L);
    CHECK(__builtin_isnan(__builtin_nanf("1")) && !__builtin_signbit(__builtin_nan("")));

    char buf[16];
    CHECK(__builtin_memset(buf, 'x', 4) == buf && buf[3] == 'x');
    __builtin_memcpy(buf, "hola", 5);
    CHECK(__builtin_strlen(buf) == 4 && __builtin_strcmp(buf, "hola") == 0);
    CHECK(__builtin_memcmp(buf, "hoja", 2) == 0);
    __builtin_memmove(buf + 1, buf, 5);
    CHECK(__builtin_strcmp(buf, "hhola") == 0);
    CHECK(__builtin_strcpy(buf, "ok") == buf && buf[2] == 0);
    char *p = __builtin_malloc(32);
    CHECK(p != 0);
    __builtin_free(p);
    CHECK(__builtin_abs(i) == 8 && __builtin_labs(-l) == l && __builtin_llabs(-3ll) == 3);
    char *a = __builtin_alloca(64);
    a[63] = 1;
    CHECK(__builtin_assume_aligned(a, 16) == a);
    __builtin_prefetch(a);
    __builtin_prefetch(a, 1, 3);
    CHECK(__builtin_object_size(a, 0) == (unsigned long)-1);
    CHECK(__builtin_object_size(a, 2) == 0);

    if (u == 0) {
        __builtin_unreachable();
    }
    if (u == 1)
        __builtin_trap();
    if (failures)
        __builtin_exit(1);
    __builtin_printf("%s", "");
    __builtin_putchar('\n' - '\n' + 'o');
    __builtin_puts("k");
    return 0;
}
