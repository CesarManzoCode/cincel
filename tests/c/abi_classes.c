/* Structures and unions by value in every classification of the ABI
 * (3.2.3): one and two eightbytes of INTEGER, SSE and both orders of
 * mixed, partial eightbytes (3, 5, 6, 7, 12 bytes), arrays and nested
 * records inside, bit-fields, unions that merge classes, unaligned fields
 * (packed: MEMORY), long double alone (X87: %st(0) result, memory
 * argument) and with company (MEMORY), and arguments that no longer fit
 * the registers and go whole on the stack. Each callee checks what it
 * received and returns a changed copy. */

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

struct b1 { char a; };
struct b3 { char a[3]; };
struct b5 { char a[5]; };
struct b6 { short a[3]; };
struct b7 { char a[7]; };
struct i8 { int a; short b; char c; };
struct f8 { float a, b; };
struct fi { float a; int b; };          /* one INTEGER eightbyte */
struct f12 { float a[3]; };             /* SSE, SSE (4 bytes) */
struct if12 { int a; float b, c; };     /* INTEGER, SSE */
struct dd { double a, b; };
struct dl { double a; long b; };
struct ld16 { long a; double b; };
struct b13 { float f; char c[9]; };     /* INTEGER, INTEGER */
struct nest { struct { float x, y; } p; int k; }; /* SSE, INTEGER */
struct arr { float v[3]; char t; };     /* SSE, INTEGER */
struct bf { unsigned a : 3, b : 5; int c : 20; };
struct bf2 { long a : 40; unsigned char b; double d; };
union ui { int i; double d; };          /* INTEGER */
union uf { float f[2]; double d; };     /* SSE */
union uld { long double x; char c; };   /* MEMORY */
struct ldx { long double x; };          /* X87 */
struct ldi { long double x; int i; };   /* MEMORY */
struct big { long v[3]; };              /* MEMORY, 24 bytes */
struct __attribute__((packed)) pk { char c; int i; }; /* unaligned: MEMORY */
struct __attribute__((aligned(16))) al { int x; };    /* INTEGER, padding */
struct ll { long a, b; };               /* INTEGER, INTEGER */

#define BYTES_FN(T, N)                                                         \
    static struct T flip_##T(struct T v)                                       \
    {                                                                          \
        for (int k = 0; k < N; k++) {                                          \
            CHECK(v.a[k] == (char)(k + 1));                                    \
            v.a[k] = (char)(v.a[k] * 3);                                       \
        }                                                                      \
        return v;                                                              \
    }                                                                          \
    static void test_##T(void)                                                 \
    {                                                                          \
        struct T v;                                                            \
        for (int k = 0; k < N; k++)                                            \
            v.a[k] = (char)(k + 1);                                            \
        struct T r = flip_##T(v);                                              \
        for (int k = 0; k < N; k++)                                            \
            CHECK(r.a[k] == (char)(3 * (k + 1)) && v.a[k] == (char)(k + 1));   \
    }

BYTES_FN(b3, 3)
BYTES_FN(b5, 5)
BYTES_FN(b7, 7)

static struct b1 inc_b1(struct b1 v) { v.a++; return v; }
static struct b6 rev_b6(struct b6 v) { short t = v.a[0]; v.a[0] = v.a[2]; v.a[2] = t; return v; }
static struct i8 mix_i8(struct i8 v) { v.a += v.b + v.c; return v; }
static struct f8 swap_f8(struct f8 v) { float t = v.a; v.a = v.b; v.b = t; return v; }
static struct fi neg_fi(struct fi v) { v.a = -v.a; v.b = -v.b; return v; }
static struct f12 sum_f12(struct f12 v) { v.a[2] = v.a[0] + v.a[1]; return v; }
static struct if12 mix_if12(struct if12 v) { v.a *= 2; v.c = v.b * 2; return v; }
static struct dd swap_dd(struct dd v) { double t = v.a; v.a = v.b; v.b = t; return v; }
static struct dl mix_dl(struct dl v) { v.b += (long)v.a; v.a = 0.5; return v; }
static struct ld16 mix_ld16(struct ld16 v) { v.b += (double)v.a; v.a = -1; return v; }
static struct b13 mix_b13(struct b13 v) { v.f += v.c[8]; v.c[0] = 'Z'; return v; }
static struct nest mix_nest(struct nest v) { v.k = (int)(v.p.x * v.p.y); return v; }
static struct arr mix_arr(struct arr v) { v.t = (char)(v.v[0] + v.v[1] + v.v[2]); return v; }
static struct bf mix_bf(struct bf v) { v.a = v.b & 7; v.c = -v.c; return v; }
static struct bf2 mix_bf2(struct bf2 v) { v.a = -v.a; v.d = v.b; return v; }
static union ui as_ui(union ui v) { v.i += 1; return v; }
static union uf as_uf(union uf v) { v.f[1] = v.f[0]; return v; }
static union uld as_uld(union uld v) { v.x *= 2; return v; }
static struct ldx half_ldx(struct ldx v) { v.x /= 2; return v; }
static struct ldi mix_ldi(struct ldi v) { v.x += v.i; v.i = 0; return v; }
static struct big rot_big(struct big v) { long t = v.v[0]; v.v[0] = v.v[1]; v.v[1] = v.v[2]; v.v[2] = t; return v; }
static struct pk inc_pk(struct pk v) { v.c++; v.i++; return v; }
static struct al inc_al(struct al v) { v.x++; return v; }

/* Eight struct dd use all eight vector registers; the ninth goes on the
 * stack even though general registers are free, and the int after it
 * still uses one. */
static double nine_dd(struct dd a, struct dd b, struct dd c, struct dd d, struct dd e,
                      struct dd f, struct dd g, struct dd h, struct dd i, int j)
{
    return a.a + b.a + c.a + d.a + e.a + f.a + g.a + h.a + i.a * 100 + i.b * 1000 + j;
}

/* A record goes whole in registers or whole on the stack: with four
 * general registers taken, struct dl (one INTEGER) takes the fifth,
 * struct ll (two INTEGER) does not fit in the one left and goes on the
 * stack, and the long after it takes the last register. */
static long squeeze(long a, long b, long c, long d, struct dl x, struct ll y, long f)
{
    return a + b + c + d + (long)x.a + x.b + y.a + y.b + f * 100;
}

static long four_big(struct big a, int x, struct big b, double y, struct big c, struct big d)
{
    return a.v[0] + b.v[1] + c.v[2] + d.v[0] + x + (long)y;
}

static long double ld_mix(struct ldx a, int i, struct ldi b, long double c, struct ldx d)
{
    return a.x + i + b.x + b.i + c + d.x;
}

static int cmp_dl(const void *x, const void *y)
{
    const struct dl *a = x, *b = y;
    return (a->a > b->a) - (a->a < b->a);
}

int main(void)
{
    test_b3();
    test_b5();
    test_b7();
    CHECK(inc_b1((struct b1){'a'}).a == 'b');
    struct b6 v6 = rev_b6((struct b6){{1, 2, 3}});
    CHECK(v6.a[0] == 3 && v6.a[1] == 2 && v6.a[2] == 1);
    struct i8 v8 = mix_i8((struct i8){1, 2, 3});
    CHECK(v8.a == 6 && v8.b == 2 && v8.c == 3);
    struct f8 f8 = swap_f8((struct f8){1.5f, 2.5f});
    CHECK(f8.a == 2.5f && f8.b == 1.5f);
    struct fi fi = neg_fi((struct fi){1.25f, 7});
    CHECK(fi.a == -1.25f && fi.b == -7);
    struct f12 f12 = sum_f12((struct f12){{1.5f, 2.0f, 0}});
    CHECK(f12.a[0] == 1.5f && f12.a[2] == 3.5f);
    struct if12 if12 = mix_if12((struct if12){4, 1.5f, 0});
    CHECK(if12.a == 8 && if12.b == 1.5f && if12.c == 3.0f);
    struct dd dd = swap_dd((struct dd){1.0, -2.0});
    CHECK(dd.a == -2.0 && dd.b == 1.0);
    struct dl dl = mix_dl((struct dl){3.75, 10});
    CHECK(dl.a == 0.5 && dl.b == 13);
    struct ld16 l16 = mix_ld16((struct ld16){5, 0.25});
    CHECK(l16.a == -1 && l16.b == 5.25);
    struct b13 b13 = {2.0f, {'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 3}};
    b13 = mix_b13(b13);
    CHECK(b13.f == 5.0f && b13.c[0] == 'Z' && b13.c[7] == 'h' && b13.c[8] == 3);
    struct nest ne = mix_nest((struct nest){{2.0f, 3.5f}, 0});
    CHECK(ne.k == 7 && ne.p.y == 3.5f);
    struct arr ar = mix_arr((struct arr){{1, 2, 3}, 0});
    CHECK(ar.t == 6 && ar.v[2] == 3);
    struct bf bf = mix_bf((struct bf){5, 30, -12345});
    CHECK(bf.a == 6 && bf.b == 30 && bf.c == 12345);
    struct bf2 bf2 = mix_bf2((struct bf2){-549755813887L, 200, 0});
    CHECK(bf2.a == 549755813887L && bf2.b == 200 && bf2.d == 200.0);
    union ui ui;
    ui.i = 41;
    CHECK(as_ui(ui).i == 42);
    union uf uf;
    uf.f[0] = 9.5f;
    uf.f[1] = 0;
    CHECK(as_uf(uf).f[1] == 9.5f);
    union uld uld;
    uld.x = 1.25L;
    CHECK(as_uld(uld).x == 2.5L);
    CHECK(half_ldx((struct ldx){5.0L}).x == 2.5L);
    struct ldi ldi = mix_ldi((struct ldi){1.5L, 2});
    CHECK(ldi.x == 3.5L && ldi.i == 0);
    struct big bg = rot_big((struct big){{1, 2, 3}});
    CHECK(bg.v[0] == 2 && bg.v[1] == 3 && bg.v[2] == 1);
    struct pk pk = {'x', 99};
    pk = inc_pk(pk);
    CHECK(pk.c == 'y' && pk.i == 100);
    struct al al = {7};
    CHECK(inc_al(al).x == 8);

    struct dd one = {1.0, 0}, last = {2.0, 3.0};
    CHECK(nine_dd(one, one, one, one, one, one, one, one, last, 5) == 8 + 200 + 3000 + 5);
    CHECK(squeeze(1, 2, 3, 4, (struct dl){6.0, 7}, (struct ll){8, 9}, 10) == 40 + 1000);
    struct big b1 = {{1, 0, 0}}, b2 = {{0, 2, 0}}, b3 = {{0, 0, 3}};
    CHECK(four_big(b1, 10, b2, 20.0, b3, b1) == 1 + 2 + 3 + 1 + 10 + 20);
    CHECK(ld_mix((struct ldx){1.0L}, 2, (struct ldi){3.0L, 4}, 5.0L, (struct ldx){6.0L}) ==
          21.0L);

    struct dl arr[4] = {{3.0, 3}, {-1.0, -1}, {2.0, 2}, {0.5, 0}};
    qsort(arr, 4, sizeof arr[0], cmp_dl);
    CHECK(arr[0].b == -1 && arr[1].b == 0 && arr[2].b == 2 && arr[3].b == 3);

    struct dl (*fp)(struct dl) = mix_dl;
    struct dl got = fp((struct dl){1.0, 1});
    CHECK(got.a == 0.5 && got.b == 2);

    if (failures)
        printf("%d failures\n", failures);
    return failures != 0;
}
