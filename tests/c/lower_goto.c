/* Lowering of goto and labels (C11 6.8.6.1): backward and forward jumps,
 * jumps out of nested loops and into blocks, and jumps that leave the scope
 * of a variable length array, which must release its memory: the loops
 * below would exhaust the stack otherwise. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static int backward(int n)
{
    int i = 0, sum = 0;
top:
    if (i < n) {
        sum += i;
        i++;
        goto top;
    }
    return sum;
}

static int forward(int x)
{
    int r = 1;
    if (x)
        goto skip;
    r = 2;
skip:
    return r;
}

static int out_of_nested_loops(int target)
{
    int found = -1;
    for (int i = 0; i < 10; i++)
        for (int j = 0; j < 10; j++)
            if (i * 10 + j == target) {
                found = i * 100 + j;
                goto done;
            }
done:
    return found;
}

static int into_block(int k)
{
    int r = 0;
    if (k)
        goto inside;
    r = 100;
    {
        int unused = 5;
        (void)unused;
    inside:
        r += 1;
    }
    return r;
}

/* Leaving the scope of a VLA by a forward goto, many times. */
static long forward_out_of_vla(int rounds, int n)
{
    long total = 0;
    for (int r = 0; r < rounds; r++) {
        {
            char buf[n];
            buf[0] = (char)r;
            buf[n - 1] = 1;
            total += buf[n - 1];
            if (r >= 0)
                goto next;
            total = -1000000;
        }
    next:;
    }
    return total;
}

/* A backward goto to before a VLA declaration releases it each time. */
static long backward_over_vla(int rounds, int n)
{
    long total = 0;
    int r = 0;
again:;
    {
        int vla[n];
        vla[n - 1] = r;
        total += vla[n - 1];
    }
    if (++r < rounds)
        goto again;
    return total;
}

/* A backward goto in the same block as the VLA, to a label before it. */
static int same_block_backward(int rounds, int n)
{
    int r = 0;
    int last = 0;
loop:;
    double big[n];
    big[0] = r;
    last = (int)big[0];
    if (++r < rounds)
        goto loop;
    return last;
}

/* Gotos inside the VLA's scope do not release it. */
static int within_vla_scope(int n)
{
    int a[n];
    int i = 0;
fill:
    a[i] = i * i;
    if (++i < n)
        goto fill;
    int sum = 0;
    for (i = 0; i < n; i++)
        sum += a[i];
    return sum;
}

static int labels_and_switch(int x)
{
    int r = 0;
    switch (x) {
    case 0:
        goto zero;
    case 1:
        r = 1;
        break;
    zero:
    default:
        r = 7;
    }
    return r;
}

int main(void)
{
    CHECK(backward(5) == 10);
    CHECK(backward(0) == 0);
    CHECK(forward(1) == 1);
    CHECK(forward(0) == 2);
    CHECK(out_of_nested_loops(57) == 507);
    CHECK(out_of_nested_loops(1000) == -1);
    CHECK(into_block(1) == 1);
    CHECK(into_block(0) == 101);

    /* 200000 rounds of 64 KiB would need 12 GiB if never released. */
    CHECK(forward_out_of_vla(200000, 65536) == 200000);
    CHECK(backward_over_vla(200000, 16384) == 199999L * 200000 / 2);
    CHECK(same_block_backward(200000, 8192) == 199999);
    CHECK(within_vla_scope(10) == 285);

    CHECK(labels_and_switch(0) == 7);
    CHECK(labels_and_switch(1) == 1);
    CHECK(labels_and_switch(5) == 7);

    return failures != 0;
}
