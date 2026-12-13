/* long double is the x87 80-bit type, 16 bytes aligned to 16 (ABI 3.1.2). */
#include <stddef.h>

_Static_assert(sizeof(long double) == 16, "long double size");
_Static_assert(_Alignof(long double) == 16, "long double alignment");
_Static_assert(sizeof(1.0L) == 16, "long double constant");

struct ld1 { char c; long double x; };
_Static_assert(sizeof(struct ld1) == 32 && offsetof(struct ld1, x) == 16, "ld1");

struct ld2 { long double x; char c; };
_Static_assert(sizeof(struct ld2) == 32, "ld2");

long double arr[3];
_Static_assert(sizeof arr == 48, "array of long double");

_Static_assert(_Alignof(max_align_t) == 16 && sizeof(max_align_t) == 32, "max_align_t");

_Static_assert(sizeof(float) == 4 && sizeof(double) == 8, "float and double");
_Static_assert(_Alignof(double) == 8, "double alignment");

long double ld_identity(long double x);

int main(void)
{
    return 0;
}
