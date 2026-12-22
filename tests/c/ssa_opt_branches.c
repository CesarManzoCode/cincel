/* Branches and blocks the -O1 optimizer proves unreachable: their side
 * effects must disappear, and those of the reachable side must all stay,
 * in order. Conditions become constant only after propagation through
 * locals, phi nodes of equal constants, switches on computed values and
 * loops whose exit is known; calls whose results are unused still run;
 * a loop with a varying counter is not folded; and the peephole pass
 * (test for cmp $0, jumps to the next block) keeps signed, unsigned and
 * floating comparisons right. */

int printf(const char *, ...);
void abort(void);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static int log_len;
static int log_buf[64];

static int note(int v)
{
    if (log_len < 64)
        log_buf[log_len++] = v;
    return v;
}

static int computed_conditions(int param)
{
    int k = 3;
    int t = k * 2;
    if (t == 6)
        note(1);
    else
        note(-1);
    int y;
    if (param)
        y = 3;
    else
        y = 3;
    if (y != 3)
        note(-2);
    while (k > 5)
        note(-3);
    switch (k + 1) {
    case 4:
        note(2);
        break;
    case 5:
        note(-4);
        break;
    default:
        note(-5);
        break;
    }
    int flag = 0;
    for (int i = 0; i < 3; i++)
        flag = 0;
    if (flag)
        note(-6);
    note(3);
    return t;
}

static int unused_results(void)
{
    int a = note(10);
    int b = note(11);
    (void)a;
    (void)b;
    return 0;
}

static int varying_loop(int n)
{
    int s = 0;
    int i = 0;
    while (i < n) {
        s += i;
        i++;
    }
    return s;
}

static int dead_after_return(int x)
{
    if (x > 0)
        return 1;
    else
        return 2;
    note(-7);
    return 3;
}

static int goto_skip(void)
{
    int r = 0;
    goto done;
    r = note(-8);
done:
    return r + 5;
}

static int compare_zero(int s, unsigned u, long l, double d)
{
    int r = 0;
    if (s)
        r |= 1;
    if (s < 0)
        r |= 2;
    if (u)
        r |= 4;
    if (u > 0)
        r |= 8;
    if (l != 0)
        r |= 16;
    if (l >= 0)
        r |= 32;
    if (d)
        r |= 64;
    if (!(d > 0))
        r |= 128;
    return r;
}

int main(int argc, char **argv)
{
    (void)argv;
    CHECK(computed_conditions(argc) == 6);
    CHECK(unused_results() == 0);
    CHECK(log_len == 5);
    CHECK(log_buf[0] == 1 && log_buf[1] == 2 && log_buf[2] == 3);
    CHECK(log_buf[3] == 10 && log_buf[4] == 11);
    CHECK(varying_loop(argc + 9) == 45);
    CHECK(dead_after_return(argc) == 1);
    CHECK(dead_after_return(-argc) == 2);
    CHECK(goto_skip() == 5);
    CHECK(log_len == 5);
    CHECK(compare_zero(0, 0, 0, 0.0) == 32 + 128);
    CHECK(compare_zero(-1, 1, -1, -0.5) == 1 + 2 + 4 + 8 + 16 + 64 + 128);
    CHECK(compare_zero(5, 4000000000u, 7, 2.0) == 1 + 4 + 8 + 16 + 32 + 64);
    double zero = 0.0;
    CHECK(compare_zero(1, 0, 0, zero / zero) == 1 + 32 + 64 + 128);
    return failures != 0;
}
