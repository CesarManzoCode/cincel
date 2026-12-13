/* Multidimensional arrays: indexing at every level, pointers to rows,
 * arrays as parameters, static and automatic initializers, and sizeof. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static int grid[3][4] = {{1, 2, 3, 4}, {5, 6, 7, 8}, {9, 10, 11, 12}};
static char cube[2][3][5];

static int sum_rows(int (*m)[4], int rows)
{
    int s = 0;
    for (int i = 0; i < rows; i++)
        for (int j = 0; j < 4; j++)
            s += m[i][j];
    return s;
}

static void transpose(int n, int a[n][n])
{
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n; j++) {
            int t = a[i][j];
            a[i][j] = a[j][i];
            a[j][i] = t;
        }
}

static void matmul(long r[3][3], long a[3][3], long b[3][3])
{
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {
            r[i][j] = 0;
            for (int k = 0; k < 3; k++)
                r[i][j] += a[i][k] * b[k][j];
        }
}

int main(void)
{
    CHECK(sizeof grid == 48);
    CHECK(sizeof grid[0] == 16);
    CHECK(grid[2][3] == 12);
    CHECK(grid[1][0] == 5);
    CHECK(*(*(grid + 1) + 2) == 7);
    CHECK(sum_rows(grid, 3) == 78);
    CHECK(sum_rows(grid + 1, 2) == 68);
    int (*row)[4] = &grid[1];
    CHECK((*row)[3] == 8);
    CHECK(row[1][0] == 9);
    CHECK(&grid[2][0] - &grid[0][0] == 8);

    for (int i = 0; i < 2; i++)
        for (int j = 0; j < 3; j++)
            for (int k = 0; k < 5; k++)
                cube[i][j][k] = (char)(i * 100 + j * 10 + k);
    CHECK(cube[1][2][4] == 124);
    CHECK(((char *)cube)[29] == 124);
    CHECK(cube[0][1][0] == 10);

    int m[4][4];
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            m[i][j] = i * 4 + j;
    transpose(4, m);
    CHECK(m[0][1] == 4);
    CHECK(m[3][2] == 11);
    CHECK(m[2][2] == 10);

    long a[3][3] = {{1, 2, 0}, {0, 1, 0}, {0, 0, 2}};
    long b[3][3] = {{1, 0, 0}, {3, 1, 0}, {0, 0, 5}};
    long r[3][3];
    matmul(r, a, b);
    CHECK(r[0][0] == 7 && r[0][1] == 2 && r[0][2] == 0);
    CHECK(r[1][0] == 3 && r[1][1] == 1 && r[2][2] == 10);

    short z[2][3] = {{1}, {[2] = 9}};
    CHECK(z[0][0] == 1 && z[0][1] == 0 && z[1][0] == 0 && z[1][2] == 9);
    return failures != 0;
}
