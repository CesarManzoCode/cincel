/* Pointer arithmetic and comparison (C11 6.5.6, 6.5.8, 6.5.9): scaling by
 * the element size, subtraction giving ptrdiff_t, pointers to arrays and
 * to VLAs, comparisons with null and between qualified versions,
 * subscripts written either way round, and compound assignment. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

struct pair {
    long a;
    char b;
};

static int vla_rows(int n)
{
    int m[3][n];
    int (*row)[n] = m;
    row++;
    return (int)((char *)row - (char *)m);
}

int main(void)
{
    int a[10];
    for (int i = 0; i < 10; i++)
        a[i] = i * i;
    int *p = a;
    CHECK(*(p + 3) == 9);
    CHECK(p[4] == 16);
    CHECK(4[p] == 16);
    CHECK(*(3 + p) == 9);
    int *q = &a[9];
    CHECK(q - p == 9);
    CHECK(sizeof(q - p) == sizeof(long));
    CHECK(p < q && q > p && p <= p && q >= q);
    CHECK(p != q);
    q -= 2;
    CHECK(*q == 49);
    q += 1;
    CHECK(*q == 64);
    CHECK(*--q == 49);
    CHECK(*q++ == 49 && *q == 64);
    CHECK(&a[10] - &a[0] == 10); /* one past the end */

    struct pair ps[4];
    struct pair *sp = ps;
    CHECK((char *)(sp + 2) - (char *)sp == 2 * sizeof(struct pair));

    int m[3][4];
    int (*row)[4] = m;
    CHECK((char *)(row + 1) - (char *)row == 4 * sizeof(int));
    CHECK(&m[2][0] - &m[0][0] == 8);
    CHECK(vla_rows(5) == 5 * sizeof(int));

    const int *cp = a;
    CHECK(cp == a); /* qualified and unqualified pointees compare */
    void *vp = a;
    CHECK(vp == a);
    int *np = 0;
    CHECK(np == 0 && !np && np == (void *)0);
    CHECK(p != 0);
    return failures != 0;
}
