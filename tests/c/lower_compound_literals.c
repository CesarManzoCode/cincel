/* Compound literals in functions (C11 6.5.2.5): each evaluation creates
 * and initializes the object again, also inside loops, and members without
 * an initializer are zero. */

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

struct big {
    long v[8];
    char tag;
};

static int sum_points(const struct point *p, int n)
{
    int s = 0;
    for (int i = 0; i < n; i++)
        s += p[i].x * 10 + p[i].y;
    return s;
}

static struct point mirror(struct point p)
{
    return (struct point){p.y, p.x};
}

int main(void)
{
    /* Re-initialized on every iteration. */
    for (int i = 0; i < 4; i++) {
        int *q = (int[2]){0};
        CHECK(q[0] == 0 && q[1] == 0);
        q[1] = 99;
        int *p = (int[]){i, i * 2};
        p[0] += 10;
        CHECK(p[0] == i + 10 && p[1] == i * 2);
    }

    /* The same literal reached again by a backward jump is new as well. */
    int rounds = 0;
    int *seen = 0;
again:;
    struct point *pt = &(struct point){.y = rounds};
    CHECK(pt->x == 0 && pt->y == rounds);
    pt->x = 77;
    seen = &pt->x;
    if (++rounds < 3)
        goto again;
    CHECK(*seen == 77);

    struct point acc = {0, 0};
    for (int i = 1; i <= 3; i++) {
        struct point d = (struct point){i, -i};
        acc.x += d.x;
        acc.y += d.y;
    }
    CHECK(acc.x == 6 && acc.y == -6);

    /* Arrays of structures and partial initializers. */
    CHECK(sum_points((struct point[]){{1, 2}, {3, 4}, {5}}, 3) == 12 + 34 + 50);
    struct big *b = &(struct big){.v[3] = 5, .tag = 'q'};
    CHECK(b->v[0] == 0 && b->v[3] == 5 && b->v[7] == 0 && b->tag == 'q');

    /* Scalars, strings and values. */
    CHECK((int){41} + 1 == 42);
    int *ip = &(int){5};
    *ip *= 2;
    CHECK(*ip == 10);
    char *s = (char[]){"hi"};
    s[0] = 'H';
    CHECK(s[0] == 'H' && s[1] == 'i' && s[2] == 0);
    CHECK(sizeof (char[]){"abc"} == 4);
    struct point m = mirror((struct point){3, 8});
    CHECK(m.x == 8 && m.y == 3);
    CHECK(mirror((struct point){1, 2}).x == 2);

    /* Initializers that read other objects are evaluated each time. */
    int v = 1;
    for (int i = 0; i < 3; i++) {
        int *w = (int[]){v, v + 1};
        v = w[1];
    }
    CHECK(v == 4);

    return failures != 0;
}
