/* Flexible array members (C11 6.7.2.1p18): the struct is laid out as if
 * the member were absent, except for its alignment. */
#include <stddef.h>

struct fam1 { int n; char data[]; };
_Static_assert(sizeof(struct fam1) == 4 && offsetof(struct fam1, data) == 4, "fam1");

struct fam2 { char c; double d[]; };
_Static_assert(sizeof(struct fam2) == 8 && offsetof(struct fam2, d) == 8, "fam2");

struct fam3 { int n; long double x[]; };
_Static_assert(sizeof(struct fam3) == 16 && _Alignof(struct fam3) == 16, "fam3");
_Static_assert(offsetof(struct fam3, x) == 16, "fam3.x");

struct fam4 { char a; char b[]; };
_Static_assert(sizeof(struct fam4) == 1 && offsetof(struct fam4, b) == 1, "fam4");

struct fam5 { struct { int x; }; short s[]; };
_Static_assert(sizeof(struct fam5) == 4 && offsetof(struct fam5, s) == 4, "fam5");

/* A struct with a flexible array member may be a union member. */
union holder { struct fam1 f; int x; };
_Static_assert(sizeof(union holder) == 4, "holder");

struct fam1 *make(void);
extern struct fam2 global_fam;

int main(void)
{
    return 0;
}
