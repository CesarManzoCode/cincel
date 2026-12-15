/* Statement expressions ({ ... }) (CONTRACT 2.1): the value is that of the
 * last expression statement; declarations are local to the braces; control
 * may leave them with return, break, continue and goto. */
int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

#define MAX(a, b) ({ __typeof__(a) a_ = (a); __typeof__(b) b_ = (b); a_ > b_ ? a_ : b_; })

struct pair { int a, b; };

static int calls;
static int next(void) { return ++calls; }

static int early(int x)
{
    int r = ({ if (x < 0) return -1; x * 2; });
    return r + 1;
}

int main(void)
{
    int x = ({ int t = 3; t * 4; });
    CHECK(x == 12);

    /* Each operand is evaluated once. */
    calls = 0;
    int m = MAX(next(), 0);
    CHECK(m == 1 && calls == 1);
    CHECK(MAX(2.5, 1.0) == 2.5);

    /* Shadowing inside the braces. */
    int y = 5;
    int z = ({ int y = 10; y + 1; });
    CHECK(y == 5 && z == 11);

    /* A void statement expression, and one whose last statement is not an
     * expression. */
    ({ y++; });
    CHECK(y == 6);
    ({ y++; ; });
    CHECK(y == 7);

    /* Struct values. */
    struct pair p = ({ struct pair q = {1, 2}; q; });
    CHECK(p.a == 1 && p.b == 2);
    CHECK(({ struct pair q = {7, 8}; q; }).b == 8);

    /* Nested, and as operands. */
    CHECK(({ ({ 1; }) + ({ 2; }); }) == 3);
    CHECK(1 + ({ 2; }) * 3 == 7);

    /* Control flow out of the braces. */
    CHECK(early(4) == 9 && early(-3) == -1);
    int sum = 0;
    for (int i = 0; i < 10; i++)
        sum += ({ if (i == 5) break; if (i & 1) continue; i; });
    CHECK(sum == 0 + 2 + 4);
    int g = 0;
    g = ({ goto out; 1; });
    g = 99;
out:
    CHECK(g == 0);

    /* Inside a loop condition, with side effects in order. */
    int n = 0;
    while (({ n++; n < 4; }))
        ;
    CHECK(n == 4);

    /* Arrays decay. */
    int *ptr = ({ static int arr[3] = {4, 5, 6}; arr; });
    CHECK(ptr[2] == 6);

    return failures != 0;
}
