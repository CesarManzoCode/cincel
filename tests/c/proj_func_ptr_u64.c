/* Constructs the real projects lean on: unions and tables of function
 * pointers (xz's filter coders, pcre2's memory control with members named
 * malloc and free), explicit casts between function pointers, void * and
 * integers (Lua's cast_sizet(&lua_newstate), its dlsym result), 64-bit
 * unsigned arithmetic (xz's CRC64 and SHA-256, zlib's 64-bit CRC words),
 * conversions between uint64_t and double (Lua's math.random), the limits
 * and format macros of <stdint.h> and <inttypes.h>, and offsetof in a
 * file-scope constant expression (pcre2's STATIC_ASSERT). */
#include <inttypes.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

/* pcre2: a memory context whose members are named like the libc. */
typedef struct memctl {
    void *(*malloc)(size_t, void *);
    void (*free)(void *, void *);
    void *memory_data;
} memctl;

static int allocations;
static void *my_malloc(size_t n, void *data) { (void)data; allocations++; return malloc(n); }
static void my_free(void *p, void *data) { (void)data; allocations--; free(p); }

/* xz: a coder with a union of function pointers. */
typedef union coder_fn {
    uint64_t (*u64)(uint64_t);
    int (*i)(int, int);
    void *(*p)(void *);
} coder_fn;

static uint64_t twice64(uint64_t x) { return x * 2; }
static int add2(int a, int b) { return a + b; }
static void *ident(void *p) { return p; }

/* pcre2: a static assertion through a file-scope typedef. */
struct frame { size_t a; uint8_t b; size_t ovector[131072]; };
#define STATIC_ASSERT(cond, msg) typedef int static_assert_##msg[(cond) ? 1 : -1]
STATIC_ASSERT(offsetof(struct frame, ovector) % sizeof(size_t) == 0, ovector_aligned);
STATIC_ASSERT(sizeof(struct frame) == 2 * sizeof(size_t) + 131072 * sizeof(size_t), frame_size);

/* xz: CRC64 (ECMA-182, reflected) with a table built at run time. */
static uint64_t crc64_table[256];

static void crc64_init(void)
{
    const uint64_t poly = UINT64_C(0xC96C5795D7870F42);
    for (unsigned i = 0; i < 256; i++) {
        uint64_t r = i;
        for (int j = 0; j < 8; j++)
            r = (r & 1) ? (r >> 1) ^ poly : r >> 1;
        crc64_table[i] = r;
    }
}

static uint64_t crc64(const uint8_t *buf, size_t size, uint64_t crc)
{
    crc = ~crc;
    while (size--)
        crc = crc64_table[*buf++ ^ (crc & 0xFF)] ^ (crc >> 8);
    return ~crc;
}

static uint32_t rotr32(uint32_t x, unsigned n) { return (x >> n) | (x << (32 - n)); }

/* Unaligned little-endian reads with memcpy, as tuklib_integer.h does. */
static uint64_t read64le(const uint8_t *p)
{
    uint64_t v;
    memcpy(&v, p, sizeof v);
    return v;
}

int main(void)
{
    memctl mc = {my_malloc, my_free, NULL};
    char *p = mc.malloc(32, mc.memory_data);
    CHECK(p != NULL && allocations == 1);
    strcpy(p, "pcre2");
    mc.free(p, mc.memory_data);
    CHECK(allocations == 0);

    coder_fn f[3];
    f[0].u64 = twice64;
    f[1].i = add2;
    f[2].p = ident;
    CHECK(f[0].u64(UINT64_C(0x8000000000000001)) == 2);
    CHECK(f[1].i(40, 2) == 42);
    CHECK(f[2].p(&f) == (void *)&f);

    /* Explicit casts: function pointer to integer and back, through void *. */
    size_t h = (size_t)&add2;
    int (*back)(int, int) = (int (*)(int, int))h;
    CHECK(back(1, 2) == 3);
    void *vp = (void *)twice64;
    uint64_t (*fp)(uint64_t) = (uint64_t (*)(uint64_t))vp;
    CHECK(fp(21) == 42);
    uintptr_t up = (uintptr_t)(void *)ident;
    CHECK(up != 0);

    /* CRC64 check value of "123456789" (ECMA-182 as used by xz). */
    crc64_init();
    CHECK(crc64((const uint8_t *)"123456789", 9, 0) == UINT64_C(0x995DC9BBDF1939FA));

    CHECK(rotr32(0x12345678u, 8) == 0x78123456u);
    uint8_t bytes[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    CHECK(read64le(bytes + 3) == UINT64_C(0x0a09080706050403));

    /* 64-bit products and shifts by variable amounts. */
    volatile unsigned sh = 63;
    uint64_t one = 1;
    CHECK((one << sh) == UINT64_C(0x8000000000000000));
    CHECK((UINT64_MAX >> sh) == 1);
    CHECK((INT64_MIN >> 62) == -2);
    uint64_t a = UINT64_C(0xFFFFFFFF), b = UINT64_C(0xFFFFFFFF);
    CHECK(a * b == UINT64_C(0xFFFFFFFE00000001));
    CHECK(UINT64_MAX / 3 == UINT64_C(0x5555555555555555));
    CHECK(UINT64_MAX % 1000 == 615);

    /* uint64_t to double and back, above 2^63 too. */
    volatile uint64_t big = UINT64_C(0xF000000000000000);
    double d = (double)big;
    CHECK(d == 17293822569102704640.0);
    CHECK((uint64_t)d == big);
    CHECK((uint64_t)(double)(UINT64_C(1) << 53) == UINT64_C(1) << 53);
    /* Lua's float from the 53 high bits of a random integer. */
    CHECK((double)(UINT64_MAX >> 11) * 0x1.0p-53 < 1.0);

    char buf[64];
    snprintf(buf, sizeof buf, "%" PRIu64 " %" PRId64 " %" PRIx64, UINT64_MAX, INT64_MIN,
             UINT64_C(0xdeadbeef));
    CHECK(strcmp(buf, "18446744073709551615 -9223372036854775808 deadbeef") == 0);
    CHECK(SIZE_MAX == UINT64_MAX && INTPTR_MAX == INT64_MAX && UINT32_MAX == 4294967295u);
    return failures != 0;
}
