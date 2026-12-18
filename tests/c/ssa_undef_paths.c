/* Variables with no store on some path to a read, where the read only
 * happens on paths that did store (the other ones are impossible at run
 * time): SSA construction gives the missing operands of the phi nodes a
 * placeholder value, which must never reach the result. Also variables
 * declared inside a loop body, whose slot is re-entered each iteration,
 * and reads that only a dead branch contains. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

/* `v` is set only when `have` is, and read only then. */
static int guarded(int have, int x)
{
    int v;
    if (have)
        v = x * 3;
    int r = 1;
    if (have)
        r = v + 1;
    return r;
}

/* Set in the first iteration, read in the later ones. */
static long first_then(int n)
{
    long prev;
    long acc = 0;
    for (int i = 0; i < n; i++) {
        if (i > 0)
            acc += prev * i;
        prev = i + 10;
    }
    return acc;
}

/* A flag records whether a value was found; the value is read only if so. */
static int search(const int *a, int n, int key)
{
    int found = 0, where;
    for (int i = 0; i < n; i++)
        if (a[i] == key) {
            where = i;
            found = 1;
        }
    return found ? where : -1;
}

/* A switch that sets a variable in every case the caller can reach. */
static double pick(int k)
{
    double d;
    switch (k & 3) {
    case 0: d = 0.5; break;
    case 1: d = 1.5; break;
    case 2: d = 2.5; break;
    case 3: d = 3.5; break;
    }
    return d;
}

/* A read in a branch that never runs. */
static int dead_read(void)
{
    int u;
    int k = 4;
    if (k < 0)
        return u;
    return k;
}

/* A declaration inside the loop body with its own initializer each time,
 * next to one assigned only on some iterations and read only on those. */
static int body_locals(int n)
{
    int total = 0;
    for (int i = 0; i < n; i++) {
        int fresh = i * 2;
        int maybe;
        if (i % 2)
            maybe = fresh + 1;
        fresh += 1;
        if (i % 2)
            total += maybe;
        total += fresh;
    }
    return total;
}

/* Floating, long double and pointer variables with impossible paths. */
static long double kinds(int sel)
{
    float f;
    long double ld;
    const char *p;
    if (sel) {
        f = 2.0f;
        ld = 0.25L;
        p = "xyz";
    }
    if (!sel)
        return -1;
    return f + ld + p[1];
}

int main(void)
{
    CHECK(guarded(0, 5) == 1);
    CHECK(guarded(1, 5) == 16);
    /* acc = 10*1 + 11*2 + 12*3 */
    CHECK(first_then(4) == 68);
    CHECK(first_then(0) == 0);
    CHECK(first_then(1) == 0);
    int arr[5] = {4, 8, 15, 16, 23};
    CHECK(search(arr, 5, 15) == 2);
    CHECK(search(arr, 5, 42) == -1);
    CHECK(pick(0) == 0.5);
    CHECK(pick(7) == 3.5);
    CHECK(dead_read() == 4);
    /* i = 0..3: fresh 1, 3, 5, 7; maybe 3 (i = 1) and 7 (i = 3) */
    CHECK(body_locals(4) == 16 + 10);
    CHECK(kinds(0) == -1);
    CHECK(kinds(1) == 2.0L + 0.25L + 'y');
    return failures != 0;
}
