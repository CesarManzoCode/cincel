/* __attribute__((packed)) (CONTRACT 2.1): layout without padding, packed
 * members, bit-fields across byte boundaries, and reads and writes of
 * members at unaligned addresses (including through pointers, copies of
 * whole structures and arguments passed by value). */
#include <stddef.h>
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

struct __attribute__((packed)) hdr {
    char tag;
    int len;
    short kind;
    long long stamp;
    double ratio;
    char tail;
};
_Static_assert(sizeof(struct hdr) == 1 + 4 + 2 + 8 + 8 + 1, "size");
_Static_assert(_Alignof(struct hdr) == 1, "alignment");
_Static_assert(offsetof(struct hdr, len) == 1 && offsetof(struct hdr, kind) == 5 &&
               offsetof(struct hdr, stamp) == 7 && offsetof(struct hdr, ratio) == 15 &&
               offsetof(struct hdr, tail) == 23, "offsets");

struct one_packed { char c; int i __attribute__((packed)); short s; };
_Static_assert(offsetof(struct one_packed, i) == 1 && offsetof(struct one_packed, s) == 6 &&
               sizeof(struct one_packed) == 8, "one packed member");

struct __attribute__((packed)) bits {
    unsigned a : 3;
    unsigned b : 7;
    unsigned c : 13;
    unsigned long long d : 41;
};
_Static_assert(sizeof(struct bits) == 8, "packed bit-fields");

/* Packed and aligned together: no padding inside, aligned as a whole. */
struct __attribute__((packed, aligned(4))) pa { char c; int i; };
_Static_assert(sizeof(struct pa) == 8 && offsetof(struct pa, i) == 1, "packed aligned");

union __attribute__((packed)) pu { char c; int i; double d; };
_Static_assert(sizeof(union pu) == 8 && _Alignof(union pu) == 1, "packed union");

struct outer { char c; struct hdr h; };
_Static_assert(offsetof(struct outer, h) == 1 && sizeof(struct outer) == 25, "nested");

static struct hdr gh = {'g', 0x11223344, 0x5566, 0x0102030405060708ll, 2.5, 'z'};

static long long sum(struct hdr h) { return h.tag + h.len + h.kind + h.stamp + (long long)h.ratio + h.tail; }

static struct hdr make(int len)
{
    struct hdr h = {0};
    h.len = len;
    h.stamp = -1;
    return h;
}

int main(void)
{
    /* Static data laid out byte by byte. */
    unsigned char bytes[sizeof gh];
    memcpy(bytes, &gh, sizeof gh);
    CHECK(bytes[0] == 'g' && bytes[1] == 0x44 && bytes[4] == 0x11 && bytes[5] == 0x66);
    CHECK(bytes[7] == 0x08 && bytes[14] == 0x01 && bytes[23] == 'z');

    /* Unaligned members of an object at an odd address. */
    struct outer o;
    memset(&o, 0, sizeof o);
    struct hdr *h = &o.h;
    h->len = -123456789;
    h->kind = -2;
    h->stamp = 0x7edcba9876543210ll;
    h->ratio = 0.75;
    h->tail = 9;
    CHECK(h->len == -123456789 && h->kind == -2 && h->stamp == 0x7edcba9876543210ll);
    CHECK(h->ratio == 0.75 && h->tail == 9 && o.c == 0);
    h->len += 10;
    h->stamp++;
    CHECK(h->len == -123456779 && h->stamp == 0x7edcba9876543211ll);

    /* Copies, arguments and results by value. */
    struct hdr copy = *h;
    CHECK(copy.stamp == h->stamp && copy.ratio == 0.75);
    CHECK(sum(gh) == 'g' + 0x11223344 + 0x5566 + 0x0102030405060708ll + 2 + 'z');
    struct hdr m = make(77);
    CHECK(m.len == 77 && m.stamp == -1 && m.tag == 0);

    /* Bit-fields. */
    struct bits b = {5, 100, 8000, 0x1ffffffffffull};
    CHECK(b.a == 5 && b.b == 100 && b.c == 8000 && b.d == 0x1ffffffffffull);
    b.c = 0x1fff;
    b.d = 0x12345678901ull;
    CHECK(b.a == 5 && b.b == 100 && b.c == 0x1fff && b.d == 0x12345678901ull);
    b.a = 0;
    CHECK(b.b == 100);

    /* Arrays of packed structures have no padding between elements. */
    struct hdr arr[3];
    CHECK(sizeof arr == 3 * 24 && (char *)&arr[1].len - (char *)&arr[0] == 25);
    for (int i = 0; i < 3; i++)
        arr[i].len = i * 1000;
    CHECK(arr[2].len == 2000);

    struct one_packed op = {1, 0x01020304, 7};
    CHECK(op.i == 0x01020304 && op.s == 7);
    return failures != 0;
}
