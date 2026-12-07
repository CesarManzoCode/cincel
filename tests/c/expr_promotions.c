/* Integer promotions (C11 6.3.1.1): types narrower than int, bit-fields
 * and enums become int in arithmetic, unary operators, shifts and switch;
 * default argument promotions turn float into double in variadic calls. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

struct bits {
    unsigned a : 3;
    int b : 5;
    unsigned long c : 40;
};

enum color { RED, GREEN };

static double vararg_double(int n, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, n);
    double d = __builtin_va_arg(ap, double);
    __builtin_va_end(ap);
    return d;
}

int main(void)
{
    char c = 'a';
    unsigned char uc = 200;
    short s = -3;
    unsigned short us = 65535;

    CHECK(sizeof(+c) == sizeof(int));
    CHECK(sizeof(-uc) == sizeof(int));
    CHECK(sizeof(~s) == sizeof(int));
    CHECK(sizeof(us << 1) == sizeof(int));
    CHECK(sizeof(c + c) == sizeof(int));
    CHECK(sizeof(c) == 1);

    CHECK(-uc == -200);
    CHECK(us + 1 == 65536);
    CHECK(~uc == -201);
    CHECK((uc << 4) == 3200);
    CHECK(us * 2 == 131070); /* int arithmetic */

    struct bits bf = {7, -16, 0xffffffffffUL};
    CHECK(bf.a + 1 == 8);
    CHECK(bf.a - 8 < 0); /* a 3-bit unsigned field promotes to int */
    CHECK(bf.b == -16);
    CHECK(bf.c + 1 == 0x10000000000UL);

    enum color e = GREEN;
    CHECK(sizeof(e + 0) == sizeof(int));
    CHECK(e + 1 == 2);

    /* shifts take the promoted type of the left operand */
    unsigned char one = 1;
    CHECK((one << 30) == 1073741824);
    CHECK(sizeof(1 << 2L) == sizeof(int));
    CHECK(sizeof(1L << 2) == sizeof(long));

    /* switch on a promoted char */
    switch (c) {
    case 'a':
        break;
    default:
        CHECK(0);
    }

    /* default argument promotions */
    float f = 2.5f;
    CHECK(vararg_double(1, f) == 2.5);
    CHECK(sizeof(f + f) == sizeof(float)); /* no promotion in arithmetic */
    return failures != 0;
}
