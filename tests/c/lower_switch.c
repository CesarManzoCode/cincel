/* Lowering of switch (C11 6.8.4.2): dense label sets become jump tables and
 * sparse ones chains of comparisons; both must pick the same labels, with
 * fall through, default anywhere, GNU ranges, nested switches and labels
 * inside other statements. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static int dense(int x)
{
    switch (x) {
    case 0: return 100;
    case 1: return 101;
    case 2: return 102;
    case 3: return 103;
    case 4: return 104;
    case 6: return 106;
    case 7: return 107;
    case 9: return 109;
    default: return -1;
    }
}

static int sparse(int x)
{
    switch (x) {
    case -5: return 1;
    case 100: return 2;
    case 1000: return 3;
    case 1 << 20: return 4;
    case -2147483647 - 1: return 5;
    case 2147483647: return 6;
    }
    return 0;
}

static int fall_through(int x)
{
    int r = 0;
    switch (x) {
    case 1:
        r += 1;
    case 2:
        r += 10;
        break;
    default:
        r += 1000;
    case 3:
        r += 100;
    }
    return r;
}

static int ranges(int x)
{
    switch (x) {
    case 1 ... 5: return 1;
    case 10 ... 10: return 2;
    case 20 ... 29: return 3;
    case 30: return 4;
    default: return 0;
    }
}

static int unsigned_switch(unsigned x)
{
    switch (x) {
    case 0xfffffff0u: return 1;
    case 0xfffffff1u: return 2;
    case 0xfffffff2u: return 3;
    case 0xfffffff3u: return 4;
    case 0xffffffffu: return 5;
    case 0: return 6;
    default: return 0;
    }
}

static int long_switch(long long x)
{
    switch (x) {
    case 0x100000000LL: return 1;
    case -0x100000000LL: return 2;
    case 0x7fffffffffffffffLL: return 3;
    case 5: return 4;
    default: return 0;
    }
}

static int char_switch(char c)
{
    switch (c) {
    case 'a': case 'e': case 'i': case 'o': case 'u': return 1;
    case -1: return 2;
    default: return 0;
    }
}

static int nested(int a, int b)
{
    int r = 0;
    switch (a) {
    case 0:
        switch (b) {
        case 0: r = 1; break;
        case 1: r = 2; break;
        default: r = 3; break;
        }
        r += 10;
        break;
    case 1:
        r = 20;
        break;
    }
    return r;
}

/* Labels inside loops and ifs of the switch body (Duff's device). */
static int duff_copy(int *to, const int *from, int count)
{
    int n = (count + 3) / 4;
    int copied = 0;
    switch (count % 4) {
    case 0: do { *to++ = *from++; copied++;
    case 3:      *to++ = *from++; copied++;
    case 2:      *to++ = *from++; copied++;
    case 1:      *to++ = *from++; copied++;
            } while (--n > 0);
    }
    return copied;
}

static int in_if(int x, int flag)
{
    switch (x) {
    case 1:
        if (flag) {
        case 2:
            return 2;
        }
        return 1;
    }
    return 0;
}

static int no_cases(int x)
{
    int r = 5;
    switch (x) {
        r = 7; /* unreachable */
    }
    switch (x)
    default:
        r += 1;
    return r;
}

static int loop_with_switch(int n)
{
    int evens = 0, odds = 0;
    for (int i = 0; i < n; i++) {
        switch (i % 2) {
        case 0:
            evens++;
            continue;
        case 1:
            odds++;
            break;
        }
        odds += 100;
    }
    return evens * 1000000 + odds;
}

static int side_effect_count;

static int controlling(int v)
{
    side_effect_count++;
    return v;
}

int main(void)
{
    int expect_dense[12] = {100, 101, 102, 103, 104, -1, 106, 107, -1, 109, -1, -1};
    for (int i = 0; i < 12; i++)
        CHECK(dense(i) == expect_dense[i]);
    CHECK(dense(-1) == -1);
    CHECK(dense(-2147483647 - 1) == -1);
    CHECK(dense(2147483647) == -1);

    CHECK(sparse(-5) == 1);
    CHECK(sparse(100) == 2);
    CHECK(sparse(1000) == 3);
    CHECK(sparse(1 << 20) == 4);
    CHECK(sparse(-2147483647 - 1) == 5);
    CHECK(sparse(2147483647) == 6);
    CHECK(sparse(0) == 0);
    CHECK(sparse(101) == 0);

    CHECK(fall_through(1) == 11);
    CHECK(fall_through(2) == 10);
    CHECK(fall_through(3) == 100);
    CHECK(fall_through(4) == 1100);

    CHECK(ranges(0) == 0);
    CHECK(ranges(1) == 1);
    CHECK(ranges(5) == 1);
    CHECK(ranges(6) == 0);
    CHECK(ranges(10) == 2);
    CHECK(ranges(20) == 3);
    CHECK(ranges(29) == 3);
    CHECK(ranges(30) == 4);
    CHECK(ranges(31) == 0);

    CHECK(unsigned_switch(0xfffffff0u) == 1);
    CHECK(unsigned_switch(0xfffffff3u) == 4);
    CHECK(unsigned_switch(0xffffffffu) == 5);
    CHECK(unsigned_switch(0) == 6);
    CHECK(unsigned_switch(0xfffffff4u) == 0);
    CHECK(unsigned_switch(1) == 0);

    CHECK(long_switch(0x100000000LL) == 1);
    CHECK(long_switch(-0x100000000LL) == 2);
    CHECK(long_switch(0x7fffffffffffffffLL) == 3);
    CHECK(long_switch(5) == 4);
    CHECK(long_switch(0) == 0);
    CHECK(long_switch(0x100000005LL) == 0);

    CHECK(char_switch('a') == 1);
    CHECK(char_switch('u') == 1);
    CHECK(char_switch('b') == 0);
    CHECK(char_switch((char)-1) == 2);

    CHECK(nested(0, 0) == 11);
    CHECK(nested(0, 1) == 12);
    CHECK(nested(0, 9) == 13);
    CHECK(nested(1, 0) == 20);
    CHECK(nested(2, 0) == 0);

    for (int count = 1; count <= 9; count++) {
        int src[9] = {1, 2, 3, 4, 5, 6, 7, 8, 9}, dst[9] = {0};
        CHECK(duff_copy(dst, src, count) == count);
        for (int k = 0; k < 9; k++)
            CHECK(dst[k] == (k < count ? src[k] : 0));
    }

    CHECK(in_if(1, 0) == 1);
    CHECK(in_if(1, 1) == 2);
    CHECK(in_if(2, 0) == 2);
    CHECK(in_if(3, 1) == 0);

    CHECK(no_cases(0) == 6);
    CHECK(loop_with_switch(5) == 3 * 1000000 + 2 * 101);

    side_effect_count = 0;
    switch (controlling(2)) {
    case 1: CHECK(0); break;
    case 2: break;
    }
    CHECK(side_effect_count == 1);

    return failures != 0;
}
