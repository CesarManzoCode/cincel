/* Lowering of &&, ||, ?:, the comma operator and conditions (C11 6.5.13 to
 * 6.5.15, 6.5.17): the right operand runs only when needed, the value is
 * exactly 0 or 1, and effects happen in the order C fixes. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static int calls;
static int trace[32];

/* Records that operand `id` ran and yields `v`. */
static int t(int id, int v)
{
    trace[calls++] = id;
    return v;
}

static int deref_if_valid(int *p)
{
    return p && *p == 42;
}

int main(void)
{
    calls = 0;
    CHECK((t(1, 0) && t(2, 1)) == 0);
    CHECK(calls == 1 && trace[0] == 1);

    calls = 0;
    CHECK((t(1, 1) && t(2, 7)) == 1);
    CHECK(calls == 2 && trace[0] == 1 && trace[1] == 2);

    calls = 0;
    CHECK((t(1, 3) || t(2, 0)) == 1);
    CHECK(calls == 1);

    calls = 0;
    CHECK((t(1, 0) || t(2, 0) || t(3, 5)) == 1);
    CHECK(calls == 3 && trace[0] == 1 && trace[1] == 2 && trace[2] == 3);

    calls = 0;
    CHECK((t(1, 1) && (t(2, 0) || t(3, 0))) == 0);
    CHECK(calls == 3);

    calls = 0;
    CHECK((t(1, 0) && t(2, 1) || t(3, 1)) == 1);
    CHECK(calls == 2 && trace[1] == 3);

    /* The value is an int that is 0 or 1. */
    CHECK((5 && 7) == 1);
    CHECK((0 || -3) == 1);
    CHECK(sizeof(1 && 2) == sizeof(int));
    CHECK((1 < 2) + (2 < 1) + !0 + !5 == 2);

    /* Side effects of the left operand happen before the right one. */
    int i = 0;
    if (i++ && i++)
        CHECK(0);
    CHECK(i == 1);
    i = 0;
    if (i++ || i++) {
    }
    CHECK(i == 2);
    i = 0;
    int r = i++ || i;
    CHECK(r == 1 && i == 1);

    /* A null pointer is never dereferenced behind &&. */
    int forty_two = 42;
    CHECK(!deref_if_valid(0));
    CHECK(deref_if_valid(&forty_two));

    /* ?: evaluates the condition and one arm only. */
    calls = 0;
    r = t(1, 1) ? t(2, 10) : t(3, 20);
    CHECK(r == 10 && calls == 2 && trace[1] == 2);
    calls = 0;
    r = t(1, 0) ? t(2, 10) : t(3, 20);
    CHECK(r == 20 && calls == 2 && trace[1] == 3);
    calls = 0;
    r = t(1, 0) ? t(2, 1) : t(3, 0) ? t(4, 2) : t(5, 3);
    CHECK(r == 3 && calls == 3 && trace[2] == 5);
    calls = 0;
    t(1, 1) ? (void)t(2, 0) : (void)t(3, 0);
    CHECK(calls == 2 && trace[1] == 2);

    /* ?: converts both arms to the common type. */
    unsigned u = 1;
    CHECK((u ? -1 : u) == 4294967295u);
    double dv = i ? 1 : 2.5;
    CHECK(dv == 1.0);

    /* The comma operator runs left to right. */
    calls = 0;
    r = (t(1, 0), t(2, 0), t(3, 7));
    CHECK(r == 7 && calls == 3 && trace[0] == 1 && trace[1] == 2 && trace[2] == 3);

    /* Floating and pointer conditions. */
    volatile double zero = 0.0;
    double nan = zero / zero;
    CHECK(nan ? 1 : 0);
    CHECK(nan && 1);
    CHECK(!(-zero));
    CHECK(!(zero || 0));
    int *np = 0;
    CHECK(!np);
    CHECK(np ? 0 : 1);
    int arr[2];
    CHECK(arr ? 1 : 0);

    /* Conditions in loops stop as soon as they are false. */
    calls = 0;
    int n = 0;
    for (int k = 0; k < 10 && t(k, k < 5); k++)
        n++;
    CHECK(n == 5 && calls == 6);
    calls = 0;
    n = 0;
    while (t(0, n < 3) || t(1, 0))
        n++;
    CHECK(n == 3 && calls == 8);
    n = 0;
    do
        n++;
    while (n < 4 && !(n == 10));
    CHECK(n == 4);

    return failures != 0;
}
