/* Designated initializers (C11 6.7.9p17-19): array indexes and member
 * names, nested designators, positional items continuing after a
 * designation, later items overriding earlier ones, arrays of unknown size
 * sized by the largest index, unions, anonymous members and the GNU range
 * designator. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

struct inner {
    int a, b;
};

struct outer {
    struct inner in;
    int c;
    int arr[3];
};

union number {
    int i;
    double d;
    char bytes[8];
};

struct with_anon {
    int tag;
    union {
        int ival;
        float fval;
    };
    struct {
        short lo, hi;
    };
};

static int sparse[] = {[4] = 4, [1] = 1, 2};
static struct outer so = {.c = 3, .in.b = 2, 9, .arr[1] = 5, 6};
static union number un = {.d = 1.5};
static int ranged[6] = {[1 ... 3] = 7, [5] = 1};

int main(void)
{
    CHECK(sizeof sparse == 5 * sizeof(int));
    CHECK(sparse[0] == 0 && sparse[1] == 1 && sparse[2] == 2 && sparse[3] == 0 &&
          sparse[4] == 4);

    CHECK(so.in.a == 0 && so.in.b == 2);
    CHECK(so.c == 9); /* the item after .in.b continues with the next member */
    CHECK(so.arr[0] == 0 && so.arr[1] == 5 && so.arr[2] == 6);

    CHECK(un.d == 1.5);
    CHECK(ranged[0] == 0 && ranged[1] == 7 && ranged[3] == 7 && ranged[4] == 0 &&
          ranged[5] == 1);

    int x = 4;
    int local[5] = {[0] = x, [2] = x + 1, [0] = 1}; /* the last [0] wins */
    CHECK(local[0] == 1 && local[1] == 0 && local[2] == 5 && local[4] == 0);

    struct outer o = {.arr = {1, 2, 3}, .in = {.b = 8}, .arr[1] = 20};
    CHECK(o.in.a == 0 && o.in.b == 8 && o.c == 0);
    CHECK(o.arr[0] == 1 && o.arr[1] == 20 && o.arr[2] == 3);

    union number n = {.bytes = {1, 2}};
    CHECK(n.bytes[0] == 1 && n.bytes[1] == 2 && n.bytes[7] == 0);
    union number first = {65};
    CHECK(first.i == 65);

    struct with_anon w = {.ival = 5, .hi = 3};
    CHECK(w.tag == 0 && w.ival == 5 && w.lo == 0 && w.hi == 3);
    struct with_anon w2 = {1, {2}, {3, 4}};
    CHECK(w2.tag == 1 && w2.ival == 2 && w2.lo == 3 && w2.hi == 4);

    char name[8] = {"abc"};
    CHECK(name[2] == 'c' && name[3] == 0 && name[7] == 0);
    char word[6] = "hello";
    char edited[6] = {[0] = 'j', [1] = 'e'};
    CHECK(word[5] == 0 && edited[0] == 'j' && edited[2] == 0);

    struct inner list[] = {[2].b = 1, {3, 4}};
    CHECK(sizeof list == 4 * sizeof(struct inner));
    CHECK(list[2].a == 0 && list[2].b == 1 && list[3].a == 3 && list[3].b == 4);
    return failures != 0;
}
