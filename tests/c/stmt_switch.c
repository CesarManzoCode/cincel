/* switch (C11 6.8.4.2): cases converted to the promoted type of the
 * controlling expression, fall-through, default anywhere in the body,
 * nested switches, case labels inside nested statements, break and
 * continue inside a switch in a loop, and the GNU case range. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static int classify(int c)
{
    switch (c) {
    case 'a' ... 'z':
        return 1;
    case '0' ... '9':
        return 2;
    case ' ':
    case '\t':
        return 3;
    default:
        return 0;
    }
}

static int fallthrough(int n)
{
    int r = 0;
    switch (n) {
    default:
        r += 100;
    case 1:
        r += 1;
    case 2:
        r += 2;
        break;
    case 3:
        r += 3;
    }
    return r;
}

static int duff(int count)
{
    int n = (count + 3) / 4, total = 0;
    switch (count % 4) {
    case 0:
        do {
            total++;
    case 3:
            total++;
    case 2:
            total++;
    case 1:
            total++;
        } while (--n > 0);
    }
    return total;
}

static int unsigned_cases(unsigned char c)
{
    switch (c) {
    case 255:
        return 1;
    case 0:
        return 2;
    }
    return 0;
}

static int long_cases(long v)
{
    switch (v) {
    case 0x100000000L:
        return 1;
    case -1:
        return 2;
    }
    return 0;
}

int main(void)
{
    CHECK(classify('q') == 1 && classify('5') == 2 && classify('\t') == 3 &&
          classify('#') == 0);
    CHECK(fallthrough(1) == 3 && fallthrough(2) == 2 && fallthrough(3) == 3 &&
          fallthrough(9) == 103);
    CHECK(duff(7) == 7 && duff(8) == 8 && duff(1) == 1);
    CHECK(unsigned_cases(255) == 1 && unsigned_cases(0) == 2);
    CHECK(long_cases(0x100000000L) == 1 && long_cases(-1) == 2 && long_cases(0) == 0);

    int odd = 0;
    for (int i = 0; i < 10; i++) {
        switch (i % 2) {
        case 0:
            continue;
        case 1:
            break;
        }
        odd++;
    }
    CHECK(odd == 5);

    int nested = 0;
    switch (1) {
    case 1:
        switch (2) {
        case 1:
            nested = -1;
            break;
        case 2:
            nested = 2;
            break;
        }
        nested *= 10;
        break;
    case 2:
        nested = -2;
    }
    CHECK(nested == 20);

    int none = 7;
    switch (none) {
        none = 0; /* unreachable statement before the first label */
    case 8:
        none = 8;
    }
    CHECK(none == 7);

    switch (3) {
        int scoped;
    case 3:
        scoped = 4;
        CHECK(scoped == 4);
    }
    return failures != 0;
}
