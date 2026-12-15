/* __typeof__, __typeof and typeof (CONTRACT 2.1): of an expression (not
 * evaluated, except for the size of a variably modified type) and of a type
 * name; qualifiers are kept. */
int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

#define SAME(a, b) __builtin_types_compatible_p(a, b)

static int side;
static int effect(void) { return ++side; }

static long gl;
static const short cs = 1;

int main(void)
{
    __typeof__(gl) a = 1;
    _Static_assert(SAME(__typeof__(a), long), "typeof variable");
    _Static_assert(SAME(__typeof(1u + 1), unsigned), "typeof expression");
    _Static_assert(SAME(typeof(int *), int *), "typeof type name");
    _Static_assert(SAME(typeof(cs), const short), "qualifier kept");
    _Static_assert(sizeof(typeof(char[7])) == 7, "array type");

    /* The operand is not evaluated. */
    side = 0;
    typeof(effect()) r = 3;
    CHECK(side == 0 && r == 3);
    _Static_assert(SAME(typeof(effect()), int), "call type");

    /* Declarators built on typeof. */
    typeof(int) arr[4] = {1, 2, 3, 4};
    typeof(arr[0]) *p = arr;
    CHECK(p[3] == 4);
    typeof(typeof(char) *) q = "x";
    CHECK(*q == 'x');
    typeof(effect) *fp = effect;
    side = 0;
    CHECK(fp() == 1);

    /* Arrays and functions keep their types. */
    _Static_assert(sizeof(typeof(arr)) == 4 * sizeof(int), "array kept");
    _Static_assert(SAME(typeof(main), int(void)), "function kept");

    /* A variably modified type. */
    int n = 5;
    int vla[n];
    typeof(vla) other;
    CHECK(sizeof other == 5 * sizeof(int));

    /* In a cast and in sizeof. */
    CHECK((typeof(a))3.9 == 3);
    CHECK(sizeof(typeof(a)) == 8);
    return failures != 0;
}
