/* Compound literals (C11 6.5.2.5): lvalues of static storage at file scope
 * and automatic storage in a block, arrays of unknown size completed by
 * their initializer, and const-qualified literals. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

struct point {
    int x, y;
};

static int *file_array = (int[]){10, 20, 30};
static struct point *file_point = &(struct point){.y = 7};

static int sum(const int *v, int n)
{
    int s = 0;
    for (int i = 0; i < n; i++)
        s += v[i];
    return s;
}

static struct point mirror(struct point p)
{
    return (struct point){p.y, p.x};
}

int main(void)
{
    CHECK(file_array[2] == 30);
    CHECK(file_point->x == 0 && file_point->y == 7);

    CHECK(sum((int[]){1, 2, 3, 4}, 4) == 10);
    CHECK(sizeof((int[]){1, 2, 3}) == 3 * sizeof(int));
    CHECK(sizeof((char[]){"abc"}) == 4);

    struct point p = mirror((struct point){1, 2});
    CHECK(p.x == 2 && p.y == 1);

    int *ip = (int[4]){[2] = 5};
    CHECK(ip[0] == 0 && ip[2] == 5 && ip[3] == 0);
    ip[0] = 9; /* a compound literal is a modifiable lvalue */
    CHECK(ip[0] == 9);

    (struct point){3, 4}.x = 8; /* assignment to the unnamed object */
    CHECK(((struct point){3, 4}).y == 4);

    const char *s = (const char[]){'h', 'i', 0};
    CHECK(s[0] == 'h' && s[2] == 0);

    for (int i = 0; i < 3; i++) {
        int *cur = &(int){i}; /* initialized each time it is evaluated */
        CHECK(*cur == i);
    }

    struct point *pp = &(struct point){.x = 1, .y = 2};
    pp->x += 10;
    CHECK(pp->x == 11);
    return failures != 0;
}
