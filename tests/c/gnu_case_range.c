/* Case ranges `case a ... b:` (CONTRACT 2.1), inclusive at both ends, with
 * signed and unsigned controlling expressions, mixed with single cases,
 * sparse and dense enough for a jump table. */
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
    case '0' ... '9':
        return 1;
    case 'a' ... 'z':
    case 'A' ... 'Z':
        return 2;
    case ' ':
        return 3;
    case -100 ... -1:
        return 4;
    default:
        return 0;
    }
}

static int dense(unsigned v)
{
    switch (v) {
    case 0 ... 2: return 10;
    case 3: return 11;
    case 4 ... 4: return 12;
    case 5 ... 9: return 13;
    }
    return -1;
}

static int wide(long v)
{
    switch (v) {
    case -0x100000000l ... -1: return -1;
    case 0: return 0;
    case 1 ... 0x7fffffffffffffffl: return 1;
    }
    return 99;
}

static int high(unsigned char u)
{
    switch (u) {
    case 0x80 ... 0xff: return 1;
    default: return 0;
    }
}

int main(void)
{
    CHECK(classify('0') == 1 && classify('5') == 1 && classify('9') == 1);
    CHECK(classify('/') == 0 && classify(':') == 0);
    CHECK(classify('a') == 2 && classify('z') == 2 && classify('M') == 2);
    CHECK(classify('[') == 0 && classify(' ') == 3);
    CHECK(classify(-1) == 4 && classify(-100) == 4 && classify(-101) == 0);
    for (unsigned i = 0; i < 12; i++) {
        int want = i < 3 ? 10 : i == 3 ? 11 : i == 4 ? 12 : i < 10 ? 13 : -1;
        CHECK(dense(i) == want);
    }
    CHECK(wide(-0x100000000l) == -1 && wide(-0x100000001l) == 99);
    CHECK(wide(0) == 0 && wide(1) == 1 && wide(0x7fffffffffffffffl) == 1);
    CHECK(high(0x7f) == 0 && high(0x80) == 1 && high(0xff) == 1);

    /* Fall-through between ranges and an enumeration range. */
    enum { A, B, C, D } e = C;
    int hits = 0;
    switch (e) {
    case A ... B: hits += 1; /* fall through */
    case C ... D: hits += 2;
    }
    CHECK(hits == 2);
    return failures != 0;
}
