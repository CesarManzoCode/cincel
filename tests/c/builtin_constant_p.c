/* __builtin_constant_p (CONTRACT 2.6): 1 exactly for the constant
 * expressions of C (integer constant expressions and floating constants),
 * 0 for anything else even if its value could be known; the operand is not
 * evaluated, and the result is itself an integer constant expression. */
int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

enum { RED = 4 };
static int global = 5;
static const int const_global = 6;

static int calls;
static int f(int x)
{
    calls++;
    return x;
}

/* The usual idiom: a constant folds, anything else calls f. */
#define TWICE(x) (__builtin_constant_p(x) ? (x) * 2 : f(x) * 2)

_Static_assert(__builtin_constant_p(1), "literal");
_Static_assert(__builtin_constant_p(RED + 3 * sizeof(int)), "integer constant expression");
_Static_assert(__builtin_constant_p((char)300), "cast");
_Static_assert(__builtin_constant_p(1 ? 2 : global), "unevaluated arm");
_Static_assert(__builtin_constant_p('a'), "character");
_Static_assert(__builtin_constant_p(2.5), "floating constant");
_Static_assert(!__builtin_constant_p(global), "variable");
_Static_assert(!__builtin_constant_p(const_global), "const variable");

static int table[__builtin_constant_p(RED) ? 3 : 1];
_Static_assert(sizeof table == 3 * sizeof(int), "array size");

int main(void)
{
    int local = 7;
    CHECK(__builtin_constant_p(10 / 3) == 1);
    CHECK(__builtin_constant_p(local) == 0);
    CHECK(__builtin_constant_p(local + 1) == 0);
    CHECK(__builtin_constant_p(f(1)) == 0);
    CHECK(__builtin_constant_p(sizeof local) == 1);

    /* Not evaluated. */
    calls = 0;
    CHECK(__builtin_constant_p(local++) == 0 && local == 7);
    CHECK(__builtin_constant_p(f(2)) == 0 && calls == 0);

    calls = 0;
    CHECK(TWICE(21) == 42 && calls == 0);
    CHECK(TWICE(local) == 14 && calls == 1);

    switch (local) {
    case __builtin_constant_p(local) + 7:
        break;
    default:
        failures++;
    }
    CHECK(sizeof(__builtin_constant_p(1)) == sizeof(int));
    return failures != 0;
}
