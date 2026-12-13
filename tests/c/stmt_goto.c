/* Labels and goto (C11 6.8.1, 6.8.6.1): labels have function scope, so a
 * goto may jump forward, backward, into and out of blocks; labels live in
 * their own name space; a VLA's scope may be left by a jump. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static int loop_with_goto(int n)
{
    int i = 0, sum = 0;
again:
    if (i >= n)
        goto done;
    sum += i++;
    goto again;
done:
    return sum;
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

static int leave_vla(int n)
{
    int count = 0;
    for (int i = 0; i < 3; i++) {
        int v[n];
        v[0] = i;
        count += v[0];
        if (i == 1)
            goto out; /* leaving the scope of a VLA is allowed */
    }
out:
    return count;
}

static int label_namespace(void)
{
    int label = 1;
label:
    if (label++ < 3)
        goto label;
    return label;
}

int main(void)
{
    CHECK(loop_with_goto(5) == 10);
    CHECK(into_block(1) == 1 && into_block(0) == 101);
    CHECK(leave_vla(4) == 1);
    CHECK(label_namespace() == 4);

    int steps = 0;
    goto forward;
backward:
    steps += 10;
    goto end;
forward:
    steps += 1;
    goto backward;
end:
    CHECK(steps == 11);
    ;
    return failures != 0;
}
