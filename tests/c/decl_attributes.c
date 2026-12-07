/* GNU attributes and asm labels (CONTRACT 2.1): aligned and packed act on
 * the layout; the others are parsed and kept. */
#include <stddef.h>

struct al1 { char c; } __attribute__((aligned(8)));
_Static_assert(sizeof(struct al1) == 8 && _Alignof(struct al1) == 8, "aligned struct");

typedef int aligned_int __attribute__((aligned(16)));
_Static_assert(_Alignof(aligned_int) == 16 && sizeof(aligned_int) == 4, "aligned typedef");

struct al2 { char c; aligned_int x; };
_Static_assert(sizeof(struct al2) == 32 && offsetof(struct al2, x) == 16, "aligned member type");

struct al3 { char c; int x __attribute__((aligned(8))); };
_Static_assert(sizeof(struct al3) == 16 && offsetof(struct al3, x) == 8, "aligned member");

struct __attribute__((packed)) pk1 { char c; int i; };
_Static_assert(sizeof(struct pk1) == 5 && _Alignof(struct pk1) == 1, "packed struct");
_Static_assert(offsetof(struct pk1, i) == 1, "packed member offset");

struct pk2 { char c; int i __attribute__((packed)); };
_Static_assert(sizeof(struct pk2) == 5, "packed member");

struct pk3 { char c; struct pk1 inner; short s; };
_Static_assert(sizeof(struct pk3) == 8 && offsetof(struct pk3, s) == 6, "packed inside");

int var_aligned __attribute__((aligned(32)));
_Static_assert(__alignof__(var_aligned) == 32, "aligned variable");

_Alignas(64) char buf[3];
_Static_assert(__alignof__(buf) == 64, "_Alignas on a variable");

__attribute__((aligned)) char max_aligned;
_Static_assert(__alignof__(max_aligned) == 16, "aligned without argument");

int f1(const char *, ...) __attribute__((format(printf, 1, 2), nonnull(1)));
void f2(void) __attribute__((__noreturn__));
static void f3(void) __attribute__((used, unused));
int f4(void) __asm__("cincel_f4_symbol");
int f4(void) __asm__("cincel_f4_symbol") __attribute__((weak));
extern int v1 __attribute__((visibility("hidden"), section(".data.cincel")));
void ctor(void) __attribute__((constructor(101)));
__extension__ typedef unsigned long long ull_t;
__inline__ static int alt_inline(void) { return 0; }
__signed__ char sc_alt;
int *__restrict__ rp;
const int __const__ *cc_alt;
volatile int __volatile__ vv_alt;

static void f3(void)
{
}

int main(void)
{
    return 0;
}
