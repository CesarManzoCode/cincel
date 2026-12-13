/* Calls through function pointers: in locals, arrays, structures and
 * static data, passed as arguments, returned from functions, to static and
 * external functions (the address of an external one comes from the GOT). */

int printf(const char *, ...);
int abs(int);
void qsort(void *, unsigned long, unsigned long, int (*)(const void *, const void *));

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static int add(int a, int b) { return a + b; }
static int sub(int a, int b) { return a - b; }
static int mul(int a, int b) { return a * b; }
int global_max(int a, int b) { return a > b ? a : b; }

typedef int (*binop)(int, int);

static binop table[] = {add, sub, mul, global_max};

struct op {
    const char *name;
    binop fn;
};

static struct op ops[] = {{"add", add}, {"max", global_max}};

static int apply(binop f, int a, int b)
{
    return f(a, b);
}

static binop pick(int k)
{
    return k ? sub : add;
}

static int fold(const int *v, int n, int (*f)(int, int), int init)
{
    for (int i = 0; i < n; i++)
        init = f(init, v[i]);
    return init;
}

static int cmp_int(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}

static long many(long a, long b, long c, long d, long e, long f, long g, long h)
{
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h;
}

int main(void)
{
    binop f = add;
    CHECK(f(2, 3) == 5);
    CHECK((*f)(2, 3) == 5);
    CHECK(table[1](10, 4) == 6);
    CHECK(table[2](6, 7) == 42);
    CHECK(table[3](6, 7) == 7);
    CHECK(ops[1].fn(-1, -2) == -1);
    CHECK(apply(mul, 3, 4) == 12);
    CHECK(apply(global_max, 3, 4) == 4);
    CHECK(pick(0)(5, 3) == 8);
    CHECK(pick(1)(5, 3) == 2);
    int v[] = {1, 2, 3, 4, 5};
    CHECK(fold(v, 5, add, 0) == 15);
    CHECK(fold(v, 5, mul, 1) == 120);
    int (*ext)(int) = abs;
    CHECK(ext(-9) == 9);
    int w[] = {5, -3, 9, 0, 2, 2, -8};
    qsort(w, 7, sizeof w[0], cmp_int);
    CHECK(w[0] == -8 && w[1] == -3 && w[2] == 0 && w[3] == 2 && w[4] == 2 && w[5] == 5 &&
          w[6] == 9);
    long (*m)(long, long, long, long, long, long, long, long) = many;
    CHECK(m(1, 1, 1, 1, 1, 1, 1, 1) == 36);
    CHECK(m(1, 2, 3, 4, 5, 6, 7, 8) == 204);
    CHECK(f == add && f != sub);
    return failures != 0;
}
