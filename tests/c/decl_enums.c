/* Enumerations (C11 6.7.2.2): constants are int, the type is compatible
 * with unsigned int when no value is negative and with int otherwise, as gcc
 * does; the packed attribute picks the smallest type. */

enum e1 { A, B, C };
_Static_assert(A == 0 && B == 1 && C == 2, "default values");
_Static_assert(sizeof(enum e1) == 4 && _Alignof(enum e1) == 4, "size");
_Static_assert((enum e1)-1 > 0, "no negative value: unsigned");
_Static_assert(__builtin_types_compatible_p(enum e1, unsigned int), "compatible type");

enum e2 { N = -1, P = 1 };
_Static_assert((enum e2)-1 < 0, "a negative value: signed");
_Static_assert(__builtin_types_compatible_p(enum e2, int), "compatible with int");

enum e3 { X = 5, Y, Z = 10, W, };
_Static_assert(Y == 6 && W == 11, "following values");

enum { MAXI = 2147483647, MINI = -2147483647 - 1 };
_Static_assert(MAXI > 0 && MINI < 0 && sizeof(MAXI) == 4, "int range");

enum __attribute__((packed)) small { S1 = 1, S2 = 200 };
_Static_assert(sizeof(enum small) == 1, "packed enum");

enum refer { R1 = 4, R2 = R1 * 2, R3 = sizeof(enum e1) + R2 };
_Static_assert(R3 == 12, "constants refer to earlier ones");

int arr[C + 1];
_Static_assert(sizeof arr == 12, "constant as array size");

enum e1 var1 = B;
enum e1;
enum e1 *pe1 = &var1;

int main(void)
{
    return 0;
}
