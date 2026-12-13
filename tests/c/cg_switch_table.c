/* switch through jump tables in .rodata: dense labels starting at zero, at
 * negative values and at large values, on int, unsigned, char and long
 * long controlling expressions; values below, inside the holes and above
 * the table go to default; fall through and GNU ranges. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static int from_zero(int x)
{
    switch (x) {
    case 0: return 10;
    case 1: return 11;
    case 2: return 12;
    case 3: return 13;
    case 5: return 15;
    case 6: return 16;
    default: return -1;
    }
}

static int negative(int x)
{
    switch (x) {
    case -3: return 1;
    case -2: return 2;
    case -1: return 3;
    case 0: return 4;
    case 1: return 5;
    case 2: return 6;
    }
    return 0;
}

static int high_unsigned(unsigned x)
{
    switch (x) {
    case 4000000000u: return 1;
    case 4000000001u: return 2;
    case 4000000002u: return 3;
    case 4000000004u: return 4;
    case 4294967295u: return 9;
    default: return 0;
    }
}

static int wide(long long x)
{
    switch (x) {
    case 10000000000LL: return 1;
    case 10000000001LL: return 2;
    case 10000000002LL: return 3;
    case 10000000003LL: return 4;
    case 10000000005LL: return 5;
    default: return 0;
    }
}

static int negative_wide(long x)
{
    switch (x) {
    case -9223372036854775807L - 1: return 1;
    case -9223372036854775807L: return 2;
    case -9223372036854775806L: return 3;
    case -9223372036854775805L: return 4;
    default: return 0;
    }
}

static int letters(char c)
{
    int r = 0;
    switch (c) {
    case 'a':
        r += 1;
    case 'b':
        r += 10;
        break;
    case 'c':
    case 'd':
        r += 100;
        break;
    case 'e':
        r += 1000;
        /* fall through */
    default:
        r += 5;
    }
    return r;
}

static int ranges(int x)
{
    switch (x) {
    case 0 ... 9: return 1;
    case 10 ... 19: return 2;
    case 20: case 21: return 3;
    default: return 0;
    }
}

int main(void)
{
    static const int expect_zero[] = {-1, 10, 11, 12, 13, -1, 15, 16, -1};
    for (int i = -1; i <= 7; i++)
        CHECK(from_zero(i) == expect_zero[i + 1]);
    CHECK(from_zero(-2147483647 - 1) == -1);
    CHECK(from_zero(2147483647) == -1);
    for (int i = -3; i <= 2; i++)
        CHECK(negative(i) == i + 4);
    CHECK(negative(-4) == 0 && negative(3) == 0);
    CHECK(high_unsigned(4000000000u) == 1);
    CHECK(high_unsigned(4000000002u) == 3);
    CHECK(high_unsigned(4000000003u) == 0);
    CHECK(high_unsigned(4000000004u) == 4);
    CHECK(high_unsigned(4294967295u) == 9);
    CHECK(high_unsigned(3999999999u) == 0);
    CHECK(high_unsigned(0) == 0);
    CHECK(wide(10000000000LL) == 1);
    CHECK(wide(10000000003LL) == 4);
    CHECK(wide(10000000004LL) == 0);
    CHECK(wide(10000000005LL) == 5);
    CHECK(wide(9999999999LL) == 0);
    CHECK(wide(10000000006LL) == 0);
    CHECK(wide(-10000000000LL) == 0);
    CHECK(negative_wide(-9223372036854775807L - 1) == 1);
    CHECK(negative_wide(-9223372036854775805L) == 4);
    CHECK(negative_wide(9223372036854775807L) == 0);
    CHECK(negative_wide(0) == 0);
    CHECK(letters('a') == 11);
    CHECK(letters('b') == 10);
    CHECK(letters('c') == 100);
    CHECK(letters('d') == 100);
    CHECK(letters('e') == 1005);
    CHECK(letters('z') == 5);
    CHECK(letters(-1) == 5);
    CHECK(ranges(0) == 1 && ranges(9) == 1 && ranges(10) == 2 && ranges(19) == 2);
    CHECK(ranges(21) == 3 && ranges(22) == 0 && ranges(-1) == 0);
    return failures != 0;
}
