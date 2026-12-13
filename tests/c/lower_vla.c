/* Lowering of variable length arrays (C11 6.7.6.2): allocation where the
 * declaration is reached, sizes evaluated once at the declarator (and at a
 * typedef), sizeof at run time, multidimensional indexing, pointers to VLA
 * types, VLA parameters, and release at the end of each iteration, on
 * break and on continue. The loops would exhaust the stack if an array
 * were not released. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static long sum_matrix(int rows, int cols, int m[rows][cols])
{
    long s = 0;
    for (int i = 0; i < rows; i++)
        for (int j = 0; j < cols; j++)
            s += m[i][j];
    return s;
}

static int size_evaluations;

static int counted(int v)
{
    size_evaluations++;
    return v;
}

static long loop_release(int rounds, int n)
{
    long total = 0;
    for (int r = 0; r < rounds; r++) {
        int a[n + (r & 7)];
        a[0] = r;
        a[n + (r & 7) - 1] = 1;
        total += a[n + (r & 7) - 1];
    }
    return total;
}

static long continue_release(int rounds, int n)
{
    long total = 0;
    for (int r = 0; r < rounds; r++) {
        char a[n];
        a[n - 1] = 2;
        if (r % 2)
            continue;
        total += a[n - 1];
    }
    return total;
}

static long break_release(int rounds, int n)
{
    long total = 0;
    for (int r = 0; r < rounds; r++) {
        while (1) {
            char a[n];
            a[0] = 3;
            total += a[0];
            break;
        }
    }
    return total;
}

static long while_release(int rounds, int n)
{
    long total = 0;
    int r = 0;
    while (r < rounds) {
        short a[n];
        a[n - 1] = 1;
        total += a[n - 1];
        r++;
    }
    return total;
}

int main(void)
{
    /* Sizes and sizeof. */
    int n = 5;
    int a[n];
    CHECK(sizeof a == 5 * sizeof(int));
    for (int i = 0; i < n; i++)
        a[i] = i * 3;
    CHECK(a[4] == 12);
    n = 100; /* the size was fixed at the declaration */
    CHECK(sizeof a == 5 * sizeof(int));

    int rows = 3, cols = 4;
    int m[rows][cols];
    CHECK(sizeof m == 12 * sizeof(int));
    CHECK(sizeof m[0] == 4 * sizeof(int));
    for (int i = 0; i < rows; i++)
        for (int j = 0; j < cols; j++)
            m[i][j] = i * 10 + j;
    CHECK(m[2][3] == 23);
    CHECK(&m[2][0] - &m[0][0] == 8);
    CHECK(sum_matrix(rows, cols, m) == 0 + 1 + 2 + 3 + 10 + 11 + 12 + 13 + 20 + 21 + 22 + 23);

    /* A pointer to a VLA type steps by the run-time row size. */
    int (*row)[cols] = m;
    row++;
    CHECK((*row)[1] == 11);
    CHECK(row - m == 1);
    CHECK(sizeof *row == 4 * sizeof(int));

    /* A fixed-length array of VLAs. */
    int k = 2;
    long fixed_outer[3][k];
    CHECK(sizeof fixed_outer == 6 * sizeof(long));
    fixed_outer[2][1] = 9;
    CHECK(fixed_outer[2][1] == 9);

    /* The size expression is evaluated once per declaration. */
    size_evaluations = 0;
    char c[counted(7)];
    CHECK(size_evaluations == 1);
    CHECK(sizeof c == 7);
    CHECK(size_evaluations == 1);

    /* A typedef fixes its size where it appears. */
    int t = 4;
    typedef int Row[t];
    t = 9;
    Row r1;
    CHECK(sizeof r1 == 4 * sizeof(int));
    CHECK(sizeof(Row) == 4 * sizeof(int));
    Row two[2];
    CHECK(sizeof two == 8 * sizeof(int));

    /* sizeof of a VLA type name evaluates the size. */
    int z = 3;
    CHECK(sizeof(int[z]) == 3 * sizeof(int));
    CHECK(sizeof(char[z][z + 1]) == 12);

    /* Declarations in a loop take their size each time. */
    for (int len = 1; len <= 4; len++) {
        int v[len];
        CHECK(sizeof v == (unsigned long)len * sizeof(int));
        for (int i = 0; i < len; i++)
            v[i] = len;
        CHECK(v[len - 1] == len);
    }

    /* 100000 rounds of about 32 KiB would need about 3 GiB if never
     * released. */
    CHECK(loop_release(100000, 8192) == 100000);
    CHECK(continue_release(100000, 32768) == 100000);
    CHECK(break_release(100000, 32768) == 300000);
    CHECK(while_release(100000, 16384) == 100000);

    return failures != 0;
}
