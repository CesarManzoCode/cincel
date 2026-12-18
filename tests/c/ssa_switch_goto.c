/* SSA construction under -O1 over irregular control flow: switch
 * statements with fall-through (dense ones become jump tables, sparse
 * ones comparison chains, so the phi nodes see many predecessors and
 * duplicate edges), backward goto loops, a goto into the middle of a
 * loop and a label at the start of the function (the first block is a
 * jump target). */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

/* Dense switch with fall-through: each case adds and falls into the next. */
static int fall(int k)
{
    int v = 0;
    switch (k) {
    case 0:
        v += 1;
        /* fall through */
    case 1:
        v += 10;
        /* fall through */
    case 2:
        v += 100;
        break;
    case 3:
    case 4:
        v = -1;
        /* fall through */
    case 5:
        v *= 7;
        break;
    default:
        v = 42;
    }
    return v;
}

/* Sparse switch inside a loop, changing two variables. */
static long sparse(int n)
{
    long acc = 0, mul = 1;
    for (int i = 0; i < n; i++) {
        switch (i * 37 % 1000) {
        case 0:
            acc += 5;
            break;
        case 37:
            mul *= 3;
            /* fall through */
        case 74:
            acc += mul;
            break;
        case 999:
            acc = -acc;
            break;
        default:
            acc += i;
            continue;
        }
        mul += 1;
    }
    return acc * 1000 + mul;
}

/* Many cases all landing on the same block: duplicate edges from one
 * jump table into a block with phi nodes. */
static int same_target(int k)
{
    int r = 3;
    switch (k) {
    case 1: case 2: case 3: case 4: case 5: case 6:
        r = 11;
        break;
    case 7:
        r = 13;
        break;
    }
    return r;
}

/* A loop written with backward gotos. */
static int goto_loop(int n)
{
    int i = 0, s = 0;
again:
    if (i >= n)
        goto out;
    s += i * i;
    i++;
    goto again;
out:
    return s;
}

/* A goto into the middle of a loop body. */
static int into_loop(int n)
{
    int i = 0, s = 100;
    goto middle;
    while (i < n) {
        s -= 1;
middle:
        s += 10;
        i++;
    }
    return s;
}

/* The first statement is a label that a later goto jumps back to. */
static int label_first(int n)
{
top:
    n = n / 2;
    if (n > 3)
        goto top;
    return n;
}

/* Two labels that jump to each other, a state machine with locals. */
static int state_machine(const char *s)
{
    int words = 0, letters = 0;
space:
    if (!*s)
        return words * 100 + letters;
    if (*s == ' ') {
        s++;
        goto space;
    }
    words++;
word:
    letters++;
    s++;
    if (*s && *s != ' ')
        goto word;
    goto space;
}

/* Switch whose cases continue and break an enclosing loop. */
static int loop_switch(int n)
{
    int a = 0, b = 0, i;
    for (i = 0; i < n; i++) {
        switch (i % 4) {
        case 0:
            a++;
            continue;
        case 1:
            b += 2;
            break;
        case 2:
            if (a > 3)
                goto end;
            b--;
            /* fall through */
        default:
            a += b;
        }
        b++;
    }
end:
    return a * 10000 + b * 100 + i;
}

int main(void)
{
    CHECK(fall(0) == 111);
    CHECK(fall(1) == 110);
    CHECK(fall(2) == 100);
    CHECK(fall(3) == -7);
    CHECK(fall(4) == -7);
    CHECK(fall(5) == 0);
    CHECK(fall(6) == 42);
    CHECK(fall(-1) == 42);
    /* i = 0: acc 5, mul 2; i = 1: mul 6, acc 11, mul 7; i = 2: acc 18,
     * mul 8; i = 3..5: acc 21, 25, 30 (continue) */
    CHECK(sparse(6) == 30 * 1000 + 8);
    CHECK(sparse(0) == 1);
    CHECK(same_target(0) == 3);
    CHECK(same_target(4) == 11);
    CHECK(same_target(7) == 13);
    CHECK(same_target(8) == 3);
    CHECK(goto_loop(0) == 0);
    CHECK(goto_loop(5) == 30);
    CHECK(into_loop(0) == 110);
    CHECK(into_loop(3) == 128);
    CHECK(label_first(100) == 3);
    CHECK(label_first(5) == 2);
    CHECK(state_machine("") == 0);
    CHECK(state_machine("  ab c  def ") == 306);
    /* i = 0: a 1; i = 1: b 2, b 3; i = 2: b 2, a 3, b 3; i = 3: a 6, b 4;
     * i = 4: a 7; i = 5: b 6, b 7; i = 6: a > 3, goto end */
    CHECK(loop_switch(10) == 7 * 10000 + 7 * 100 + 6);
    CHECK(loop_switch(3) == 3 * 10000 + 3 * 100 + 3);
    return failures != 0;
}
