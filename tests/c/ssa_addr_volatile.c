/* Which slots -O1 may promote: a variable whose address is taken in only
 * one branch must stay in memory on every path (writes through the
 * pointer are seen by later direct reads and the other way around), an
 * address stored in memory or passed to a function escapes, volatile
 * objects keep every access, unions read with another type keep their
 * bytes, and aggregates and arrays stay in memory. */

int printf(const char *, ...);
void *memcpy(void *, const void *, unsigned long);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static void bump(int *p)
{
    *p += 5;
}

/* The address is taken only when `take` is set; the loop then mixes
 * direct and indirect updates. */
static int one_branch(int take, int n)
{
    int x = 1;
    int *p = 0;
    if (take)
        p = &x;
    for (int i = 0; i < n; i++) {
        x += i;
        if (p)
            *p *= 2;
    }
    if (p)
        bump(p);
    return x;
}

/* The address escapes through a global pointer that a callee writes. */
static int *saved;

static void write_saved(int v)
{
    *saved = v;
}

static int escape_global(void)
{
    int local = 3;
    saved = &local;
    write_saved(9);
    return local;
}

/* The address escapes by being stored into a structure. */
struct holder {
    long *ptr;
};

static long escape_struct(void)
{
    long v = 4;
    struct holder h;
    h.ptr = &v;
    *h.ptr = 40;
    return v;
}

/* volatile locals keep each load and store; a volatile read in a loop
 * still sees each assignment. */
static int volatile_loop(int n)
{
    volatile int counter = 0;
    int plain = 0;
    for (int i = 0; i < n; i++) {
        counter = counter + 2;
        plain += counter;
    }
    return plain * 1000 + counter;
}

/* A volatile access to an ordinary variable through a cast. */
static int volatile_cast(void)
{
    int v = 7;
    *(volatile int *)&v = 8;
    return v;
}

/* A union read through a different member than it was written with. */
static unsigned union_pun(float f)
{
    union {
        float f;
        unsigned u;
    } u;
    u.f = f;
    return u.u;
}

/* A structure with one member, copied as a whole. */
struct one {
    int v;
};

static int struct_one(int n)
{
    struct one a = {1}, b;
    for (int i = 0; i < n; i++) {
        a.v *= 3;
        b = a;
        a.v = b.v + 1;
    }
    return a.v;
}

/* An array indexed by a variable and by constants. */
static int array_local(int k)
{
    int arr[4] = {1, 2, 3, 4};
    arr[0] = 10;
    arr[k] += 100;
    return arr[0] + arr[1] + arr[2] + arr[3];
}

/* memcpy into a scalar. */
static double from_bytes(void)
{
    double d = 0;
    unsigned char b[8] = {0, 0, 0, 0, 0, 0, 0xf0, 0x3f};
    memcpy(&d, b, 8);
    return d;
}

/* A variable both promoted (direct uses) and whose address is compared. */
static int addr_compare(void)
{
    int a = 1, b = 2;
    int *p = &a;
    if (p == &b)
        return -1;
    a = 5;
    return *p + b;
}

int main(void)
{
    CHECK(one_branch(0, 4) == 1 + 0 + 1 + 2 + 3);
    /* x: 1 -> (1 + 0) * 2 = 2 -> (2 + 1) * 2 = 6 -> (6 + 2) * 2 = 16 ->
     * (16 + 3) * 2 = 38, then + 5 */
    CHECK(one_branch(1, 4) == 43);
    CHECK(one_branch(1, 0) == 6);
    CHECK(escape_global() == 9);
    CHECK(escape_struct() == 40);
    /* counter: 2, 4, 6, 8; plain: 2 + 4 + 6 + 8 = 20 */
    CHECK(volatile_loop(4) == 20 * 1000 + 8);
    CHECK(volatile_cast() == 8);
    CHECK(union_pun(1.0f) == 0x3f800000u);
    CHECK(union_pun(-2.0f) == 0xc0000000u);
    /* 1 -> 4 -> 13 -> 40 */
    CHECK(struct_one(3) == 40);
    CHECK(array_local(0) == 110 + 2 + 3 + 4);
    CHECK(array_local(2) == 10 + 2 + 103 + 4);
    CHECK(from_bytes() == 1.0);
    CHECK(addr_compare() == 7);
    return failures != 0;
}
