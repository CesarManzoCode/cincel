/* Bit-field reads and writes at the limits of their widths: values wrap to
 * the width (unsigned modulo 2^w; signed fields, by cincel's definition of
 * the implementation-defined conversion, too), neighbors keep their bits,
 * and an assignment yields the value the field holds afterwards. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

struct S {
    signed int a : 3;
    unsigned int b : 3;
    int c : 1;
    unsigned d : 1;
    long long e : 40;
    unsigned long long f : 64;
    _Bool g : 1;
    unsigned h : 31;
    signed int i : 32;
};

struct __attribute__((packed)) P {
    char x;
    unsigned y : 12;
    char z;
};

struct Wide {
    unsigned char lo : 4;
    unsigned char hi : 4;
    unsigned short mid : 9;
    unsigned long long top : 63;
};

static struct S init = {-4, 7, -1, 1, -5, 123, 1, 0x7fffffff, -1};

static void fill(struct S *p)
{
    p->a = -1;
    p->b = 5;
    p->c = -1;
    p->d = 1;
    p->e = -2;
    p->f = 0x8000000000000001ull;
    p->g = 1;
    p->h = 0x55555555u;
    p->i = 0x12345678;
}

static int same_as_filled(struct S *p)
{
    return p->a == -1 && p->b == 5 && p->c == -1 && p->d == 1 && p->e == -2 &&
           p->f == 0x8000000000000001ull && p->g == 1 && p->h == (0x55555555u & 0x7fffffffu) &&
           p->i == 0x12345678;
}

int main(void)
{
    struct S s = {0};

    /* Signed 3-bit field: -4 .. 3. */
    s.a = 3;
    CHECK(s.a == 3);
    s.a = -4;
    CHECK(s.a == -4);
    s.a = 4;
    CHECK(s.a == -4);
    s.a = -1;
    CHECK(s.a == -1);
    CHECK((s.a = 5) == -3);
    s.a = 3;
    s.a += 1;
    CHECK(s.a == -4);

    /* Unsigned 3-bit field: 0 .. 7, modulo 8. */
    s.b = 7;
    CHECK(s.b == 7);
    s.b = 8;
    CHECK(s.b == 0);
    CHECK((s.b = 9) == 1);
    s.b = 7;
    s.b += 1;
    CHECK(s.b == 0);
    s.b = 7;
    CHECK(s.b++ == 7 && s.b == 0);
    s.b = 0;
    CHECK(--s.b == 7);
    s.b = 3;
    s.b *= 3;
    CHECK(s.b == 1);
    s.b = 6;
    s.b >>= 1;
    CHECK(s.b == 3);
    s.b |= 4;
    CHECK(s.b == 7);

    /* Signed and unsigned 1-bit fields. */
    s.c = -1;
    CHECK(s.c == -1);
    s.c = 1;
    CHECK(s.c == -1);
    s.c = 0;
    CHECK(s.c == 0);
    s.d = 1;
    s.d++;
    CHECK(s.d == 0);
    s.d--;
    CHECK(s.d == 1);

    /* A 40-bit signed field. */
    s.e = 0x7fffffffffLL;
    CHECK(s.e == 0x7fffffffffLL);
    s.e = -(1LL << 39);
    CHECK(s.e == -(1LL << 39));
    s.e = -1;
    CHECK(s.e == -1);
    s.e = 0x7fffffffffLL;
    s.e++;
    CHECK(s.e == -(1LL << 39));

    /* A 64-bit field covers its whole unit. */
    s.f = ~0ull;
    CHECK(s.f == ~0ull);
    s.f += 1;
    CHECK(s.f == 0);

    /* _Bool field: conversion to _Bool, then ++ and --. */
    s.g = 5;
    CHECK(s.g == 1);
    s.g = 0;
    s.g++;
    CHECK(s.g == 1);
    s.g--;
    CHECK(s.g == 0);
    s.g--;
    CHECK(s.g == 1);

    /* Wider fields at their limits. */
    s.h = 0x7fffffff;
    CHECK(s.h == 0x7fffffff);
    s.h = 0x80000000u;
    CHECK(s.h == 0);
    s.i = -2147483647 - 1;
    CHECK(s.i == -2147483647 - 1);
    s.i = 2147483647;
    CHECK(s.i == 2147483647);

    /* Writing one field keeps the bits of the others. */
    fill(&s);
    CHECK(same_as_filled(&s));
    s.b = 0;
    s.b = 5;
    s.a = 0;
    s.a = -1;
    s.h = 0;
    s.h = 0x55555555u;
    s.e = 0;
    s.e = -2;
    CHECK(same_as_filled(&s));
    struct S copy = s;
    CHECK(same_as_filled(&copy));

    /* Through a pointer and in a volatile object. */
    struct S *p = &s;
    p->b = 2;
    p->a = p->b + 1;
    CHECK(s.a == 3 && s.b == 2);
    volatile struct S vs = {0};
    vs.b = 6;
    vs.a = -2;
    CHECK(vs.b == 6 && vs.a == -2);

    /* Static initializer. */
    CHECK(init.a == -4 && init.b == 7 && init.c == -1 && init.d == 1);
    CHECK(init.e == -5 && init.f == 123 && init.g == 1 && init.h == 0x7fffffff && init.i == -1);

    /* Automatic initializer with designators. */
    struct S d = {.b = 6, .e = -7, .g = 1};
    CHECK(d.a == 0 && d.b == 6 && d.e == -7 && d.g == 1 && d.f == 0 && d.i == 0);

    /* Packed record: only the field's bytes change. */
    struct P pk = {'x', 0, 'z'};
    pk.y = 0xfff;
    CHECK(pk.x == 'x' && pk.z == 'z' && pk.y == 0xfff);
    pk.y += 1;
    CHECK(pk.y == 0 && pk.x == 'x' && pk.z == 'z');
    pk.y = 0xabc;
    CHECK(pk.y == 0xabc);

    struct Wide w = {0};
    w.lo = 15;
    w.hi = 1;
    w.mid = 511;
    w.top = 0x7fffffffffffffffull;
    CHECK(w.lo == 15 && w.hi == 1 && w.mid == 511 && w.top == 0x7fffffffffffffffull);
    w.mid++;
    CHECK(w.mid == 0 && w.lo == 15 && w.hi == 1);
    w.top++;
    CHECK(w.top == 0);

    /* Bit-fields promote in arithmetic. */
    s.b = 7;
    CHECK(s.b + 1 == 8);
    s.a = -4;
    CHECK(s.a * 2 == -8);

    return failures != 0;
}
