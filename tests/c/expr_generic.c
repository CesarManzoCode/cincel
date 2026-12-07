/* Generic selection (C11 6.5.1.1): the controlling expression goes through
 * lvalue conversion, so arrays decay and qualifiers are dropped; default
 * is chosen when nothing else matches; the unchosen associations are not
 * evaluated. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

#define KIND(x)                                                                \
    _Generic((x), char: 1, signed char: 2, unsigned char: 3, short: 4, int: 5,   \
             unsigned: 6, long: 7, unsigned long: 8, long long: 9, float: 10,    \
             double: 11, long double: 12, char *: 13, const char *: 14,          \
             default: 0)

struct s {
    int x;
};

int main(void)
{
    char c = 0;
    const int ci = 0;
    char buf[4];
    const char *str = "x";
    struct s v = {0};
    int side = 0;

    CHECK(KIND(c) == 1);
    CHECK(KIND((signed char)0) == 2);
    CHECK(KIND((unsigned char)0) == 3);
    CHECK(KIND(c + c) == 5);
    CHECK(KIND(ci) == 5);
    CHECK(KIND(1u) == 6);
    CHECK(KIND(1L) == 7);
    CHECK(KIND(1UL) == 8);
    CHECK(KIND(1LL) == 9);
    CHECK(KIND(1.0f) == 10);
    CHECK(KIND(1.0) == 11);
    CHECK(KIND(1.0L) == 12);
    CHECK(KIND(buf) == 13);
    CHECK(KIND("lit") == 13);
    CHECK(KIND(str) == 14);
    CHECK(KIND(v) == 0);
    CHECK(KIND((short)1) == 4);
    CHECK(_Generic(v, struct s: 1, default: 2) == 1);
    CHECK(_Generic(main, int (*)(void): 1, default: 2) == 1);
    CHECK(_Generic(side, int: 1, double: side++) == 1 && side == 0);
    CHECK(_Generic(0, default: 7) == 7);
    return failures != 0;
}
