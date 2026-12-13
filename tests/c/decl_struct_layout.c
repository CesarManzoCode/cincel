/* Struct layout of the System V x86-64 ABI (3.1.2): padding, nesting,
 * anonymous members (C11 6.7.2.1p13), _Alignas and offsetof. */
#include <stddef.h>

struct a { char c; int i; };
_Static_assert(sizeof(struct a) == 8 && _Alignof(struct a) == 4, "struct a");
_Static_assert(offsetof(struct a, i) == 4, "a.i");

struct b { char c; double d; char e; };
_Static_assert(sizeof(struct b) == 24 && _Alignof(struct b) == 8, "struct b");
_Static_assert(offsetof(struct b, d) == 8 && offsetof(struct b, e) == 16, "b members");

struct d { short s; char c[3]; };
_Static_assert(sizeof(struct d) == 6 && _Alignof(struct d) == 2, "struct d");
_Static_assert(offsetof(struct d, c) == 2, "d.c");

struct e { char c; struct a x; };
_Static_assert(sizeof(struct e) == 12 && offsetof(struct e, x) == 4, "struct e");
_Static_assert(offsetof(struct e, x.i) == 8, "e.x.i");

struct f { int i; _Alignas(16) char c; };
_Static_assert(sizeof(struct f) == 32 && _Alignof(struct f) == 16, "struct f");
_Static_assert(offsetof(struct f, c) == 16, "f.c");

struct g { char c; _Alignas(double) char d; };
_Static_assert(sizeof(struct g) == 16 && offsetof(struct g, d) == 8, "struct g");

struct h {
    int a;
    struct { int b; int c; };
    union { char d; long e; };
};
_Static_assert(sizeof(struct h) == 24 && _Alignof(struct h) == 8, "struct h");
_Static_assert(offsetof(struct h, b) == 4 && offsetof(struct h, c) == 8, "h anonymous struct");
_Static_assert(offsetof(struct h, d) == 16 && offsetof(struct h, e) == 16, "h anonymous union");

struct p { char c; void *p; };
_Static_assert(sizeof(struct p) == 16 && offsetof(struct p, p) == 8, "struct p");

struct q { char c[5]; int i[2]; };
_Static_assert(sizeof(struct q) == 16 && offsetof(struct q, i) == 8, "struct q");
_Static_assert(offsetof(struct q, i[1]) == 12, "q.i[1]");

struct r { struct r *next; struct q arr[3]; };
_Static_assert(sizeof(struct r) == 56 && offsetof(struct r, arr[2].i) == 48, "struct r");

struct only_char { char a, b, c; };
_Static_assert(sizeof(struct only_char) == 3 && _Alignof(struct only_char) == 1, "chars");

struct with_ptrs { int (*fp)(void); char *s; short n; };
_Static_assert(sizeof(struct with_ptrs) == 24, "pointers");

/* Qualifiers do not change size or alignment. */
_Static_assert(sizeof(const volatile struct b) == 24, "qualified");

union u1 { char c; int i; double d; };
_Static_assert(sizeof(union u1) == 8 && _Alignof(union u1) == 8, "union u1");

union u2 { char c[5]; int i; };
_Static_assert(sizeof(union u2) == 8 && _Alignof(union u2) == 4, "union u2");
_Static_assert(offsetof(union u2, i) == 0, "union members at 0");

union u3 { long double ld; char c; };
_Static_assert(sizeof(union u3) == 16 && _Alignof(union u3) == 16, "union u3");

union u4 { struct { char x, y; }; short s; };
_Static_assert(sizeof(union u4) == 2 && offsetof(union u4, y) == 1, "union u4");

int main(void)
{
    return 0;
}
