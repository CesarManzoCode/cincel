/* Bit-field layout of the System V x86-64 ABI (3.1.2): a field never
 * crosses a unit of its declared type, unnamed fields do not affect the
 * alignment, a zero-width field closes the unit, packed fields share bytes. */
#include <stddef.h>

struct bf1 { int a : 3; int b : 5; int c : 24; };
_Static_assert(sizeof(struct bf1) == 4 && _Alignof(struct bf1) == 4, "bf1");

struct bf2 { int a : 30; int b : 4; };
_Static_assert(sizeof(struct bf2) == 8, "bf2: b starts a new int");

struct bf3 { char a : 3; char b : 6; };
_Static_assert(sizeof(struct bf3) == 2 && _Alignof(struct bf3) == 1, "bf3");

struct bf4 { char c; int a : 4; };
_Static_assert(sizeof(struct bf4) == 4 && _Alignof(struct bf4) == 4, "bf4");

struct bf5 { char c; int : 0; char d; };
_Static_assert(sizeof(struct bf5) == 5 && _Alignof(struct bf5) == 1, "bf5");
_Static_assert(offsetof(struct bf5, d) == 4, "bf5.d");

struct bf6 { long long a : 40; int b : 20; };
_Static_assert(sizeof(struct bf6) == 8 && _Alignof(struct bf6) == 8, "bf6");

struct bf7 { char a; short b : 9; };
_Static_assert(sizeof(struct bf7) == 4 && _Alignof(struct bf7) == 2, "bf7");

struct bf8 { unsigned a : 1; unsigned : 0; unsigned b : 1; };
_Static_assert(sizeof(struct bf8) == 8, "bf8");

struct bf9 { char a; int : 4; char b; };
_Static_assert(sizeof(struct bf9) == 3 && _Alignof(struct bf9) == 1, "bf9");
_Static_assert(offsetof(struct bf9, b) == 2, "bf9.b");

struct bf10 { _Bool x : 1; _Bool y : 1; unsigned char z : 6; };
_Static_assert(sizeof(struct bf10) == 1, "bf10");

struct bf11 { unsigned long long a : 64; };
_Static_assert(sizeof(struct bf11) == 8, "bf11");

struct bf12 { int a : 1; char b; };
_Static_assert(sizeof(struct bf12) == 4 && offsetof(struct bf12, b) == 1, "bf12");

enum color { RED, GREEN, BLUE };
struct bf13 { enum color c : 2; unsigned short s : 3; };
_Static_assert(sizeof(struct bf13) == 4, "bf13");

union bfu { int a : 3; char b; };
_Static_assert(sizeof(union bfu) == 4 && _Alignof(union bfu) == 4, "bfu");

struct __attribute__((packed)) pk1 { char c; int a : 4; int b : 30; };
_Static_assert(sizeof(struct pk1) == 6 && _Alignof(struct pk1) == 1, "packed bit-fields");

int main(void)
{
    return 0;
}
