/* __builtin_types_compatible_p (CONTRACT 2.6): 1 if the two type names are
 * compatible ignoring top-level qualifiers, an integer constant expression;
 * typedefs are their types, enums differ from other enums. */
int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

#define TC(a, b) __builtin_types_compatible_p(a, b)

typedef int myint;
typedef struct { int x; } anon1;
typedef struct { int x; } anon2;
enum e1 { E1 };
enum e2 { E2 };

_Static_assert(TC(int, int) && TC(int, myint) && TC(int, signed), "same type");
_Static_assert(TC(const int, int) && TC(volatile long, long), "top-level qualifiers");
_Static_assert(!TC(const int *, int *), "qualifiers below the top count");
_Static_assert(!TC(int, unsigned) && !TC(long, long long) && !TC(int, long), "distinct");
_Static_assert(!TC(char, signed char) && !TC(char, unsigned char), "plain char");
_Static_assert(TC(int[3], int[3]) && TC(int[], int[5]) && !TC(int[2], int[3]), "arrays");
_Static_assert(TC(int (*)(int), int (*)(int)) && !TC(int (*)(int), int (*)(long)), "functions");
_Static_assert(TC(int (*)(), int (*)(int)), "unprototyped");
_Static_assert(!TC(anon1, anon2) && TC(anon1, anon1), "structs");
_Static_assert(!TC(enum e1, enum e2), "enums");
_Static_assert(!TC(float, double) && !TC(double, long double), "floating");
_Static_assert(TC(__typeof__(1u + 1), unsigned), "with typeof");

int main(void)
{
    double d = 1.0;
    int kind = TC(__typeof__(d), double) ? 1 : TC(__typeof__(d), float) ? 2 : 0;
    CHECK(kind == 1);
    int arr[TC(int, myint) + 1];
    CHECK(sizeof arr == 2 * sizeof(int));
    CHECK(sizeof(TC(int, int)) == sizeof(int));
    return failures != 0;
}
