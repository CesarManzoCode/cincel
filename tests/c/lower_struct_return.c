/* Structures and unions passed and returned by value: small ones in
 * registers, large ones and those with long double in memory (System V
 * classification), results used directly, through function pointers, as
 * arguments, in ?: and from va_arg. */

#include <stdarg.h>

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

struct small { int a, b; };
struct pair { long x; long y; };
struct mixed { double d; int i; };
struct floats { float a, b, c; };
struct large { long v[5]; };
struct with_ld { long double ld; int tag; };
struct bytes { char c[3]; };
union u { int i; float f; double d; };

static struct small make_small(int a, int b)
{
    struct small s = {a, b};
    return s;
}

static struct pair make_pair(long x)
{
    return (struct pair){x, -x};
}

static struct mixed make_mixed(double d, int i)
{
    struct mixed m;
    m.d = d;
    m.i = i;
    return m;
}

static struct floats make_floats(float a)
{
    struct floats f = {a, a * 2, a * 3};
    return f;
}

static struct large make_large(long base)
{
    struct large l;
    for (int i = 0; i < 5; i++)
        l.v[i] = base + i;
    return l;
}

static struct with_ld make_ld(long double v)
{
    return (struct with_ld){v, 9};
}

static struct bytes make_bytes(void)
{
    return (struct bytes){{'a', 'b', 'c'}};
}

static union u make_union(double d)
{
    union u x;
    x.d = d;
    return x;
}

static long sum_large(struct large l)
{
    long s = 0;
    for (int i = 0; i < 5; i++)
        s += l.v[i];
    l.v[0] = -1000; /* the caller's copy must not change */
    return s;
}

static int sum_small(struct small s, struct small t)
{
    s.a = 100;
    return t.a + t.b;
}

static struct large chain(struct large l)
{
    l.v[4] *= 2;
    return l;
}

static struct small pick(int c)
{
    return c ? make_small(1, 2) : make_small(3, 4);
}

static long sum_variadic(int n, ...)
{
    va_list ap;
    va_start(ap, n);
    long s = 0;
    for (int i = 0; i < n; i++) {
        struct pair p = va_arg(ap, struct pair);
        struct large l = va_arg(ap, struct large);
        s += p.x + p.y + l.v[0];
    }
    va_end(ap);
    return s;
}

static struct small recursive(int n)
{
    if (n == 0)
        return make_small(0, 0);
    struct small s = recursive(n - 1);
    s.a += n;
    s.b += 1;
    return s;
}

int main(void)
{
    struct small s = make_small(3, 4);
    CHECK(s.a == 3 && s.b == 4);
    CHECK(make_small(5, 6).b == 6);
    struct pair p = make_pair(7);
    CHECK(p.x == 7 && p.y == -7);
    struct mixed m = make_mixed(1.5, -2);
    CHECK(m.d == 1.5 && m.i == -2);
    struct floats f = make_floats(1.5f);
    CHECK(f.a == 1.5f && f.b == 3.0f && f.c == 4.5f);
    struct large l = make_large(10);
    CHECK(l.v[0] == 10 && l.v[4] == 14);
    CHECK(make_large(100).v[2] == 102);
    struct with_ld w = make_ld(2.5L);
    CHECK(w.ld == 2.5L && w.tag == 9);
    struct bytes b = make_bytes();
    CHECK(b.c[0] == 'a' && b.c[2] == 'c');
    union u un = make_union(0.25);
    CHECK(un.d == 0.25);

    CHECK(sum_large(l) == 10 + 11 + 12 + 13 + 14);
    CHECK(l.v[0] == 10);
    CHECK(sum_small(s, make_small(20, 22)) == 42);
    CHECK(s.a == 3);
    CHECK(chain(chain(l)).v[4] == 56);
    CHECK(sum_large(make_large(0)) == 10);

    struct small (*fn)(int, int) = make_small;
    CHECK(fn(8, 9).a == 8);
    CHECK(pick(1).a == 1 && pick(0).b == 4);
    struct small q = 1 ? make_small(5, 5) : s;
    CHECK(q.a == 5);

    /* Assigning a call result to the object passed to it. */
    l = chain(l);
    CHECK(l.v[4] == 28 && l.v[0] == 10);

    CHECK(sum_variadic(2, make_pair(1), make_large(5), (struct pair){10, 20}, make_large(7)) ==
          1 - 1 + 5 + 10 + 20 + 7);

    struct small r = recursive(4);
    CHECK(r.a == 10 && r.b == 4);
    return failures != 0;
}
