/* Dynamic stack reservation: variable length arrays inside loops (released
 * at the end of each iteration), alloca, objects aligned beyond 16 bytes
 * in the frame, and calls made while the stack pointer has moved. */

int printf(const char *, ...);
void *alloca(unsigned long);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static long sum(const long *v, int n)
{
    long s = 0;
    for (int i = 0; i < n; i++)
        s += v[i];
    return s;
}

static int vla_loop(int rounds)
{
    char *first = 0;
    int ok = 1;
    for (int r = 1; r <= rounds; r++) {
        long v[r * 10];
        for (int i = 0; i < r * 10; i++)
            v[i] = i;
        if (sum(v, r * 10) != (long)(r * 10) * (r * 10 - 1) / 2)
            ok = 0;
        if (((unsigned long)v & 15) != 0)
            ok = 0;
        char marker;
        if (!first)
            first = &marker;
        else if (&marker != first)
            ok = 0;
    }
    return ok;
}

static int matrix(int n)
{
    int m[n][n + 1];
    for (int i = 0; i < n; i++)
        for (int j = 0; j <= n; j++)
            m[i][j] = i * (n + 1) + j;
    return (int)sizeof m == n * (n + 1) * (int)sizeof(int) && m[n - 1][n] == n * (n + 1) - 1;
}

static int use_alloca(int n)
{
    int *p = alloca((unsigned long)n * sizeof(int));
    int *q = alloca(3);
    if (((unsigned long)p & 15) != 0 || ((unsigned long)q & 15) != 0)
        return 0;
    for (int i = 0; i < n; i++)
        p[i] = i + 1;
    q[0] = 0;
    int s = 0;
    for (int i = 0; i < n; i++)
        s += p[i];
    return s == n * (n + 1) / 2;
}

static int over_aligned(void)
{
    char before = 1;
    _Alignas(64) char line[64];
    _Alignas(32) int quad[8];
    char after = 2;
    line[0] = before;
    quad[7] = after;
    return ((unsigned long)line & 63) == 0 && ((unsigned long)quad & 31) == 0 && line[0] == 1 &&
           quad[7] == 2;
}

int main(void)
{
    CHECK(vla_loop(50));
    CHECK(matrix(7));
    CHECK(use_alloca(100));
    CHECK(over_aligned());
    int n = 5;
    long big[n];
    for (int i = 0; i < n; i++)
        big[i] = 1L << (40 + i);
    CHECK(sum(big, n) == (1L << 40) * 31);
    return failures != 0;
}
