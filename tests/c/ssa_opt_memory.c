/* Memory and the -O1 optimizer: value numbering reuses loads and forwards
 * stores only while nothing that may alias intervenes, and dead store
 * elimination keeps every store some later access may read. Covers
 * pointer parameters that may point to the same object, stores through
 * pointers to locals and globals, bytes of an object changed through a
 * char pointer, unions read with another type, struct copies followed by
 * changes to the source, memset over stored values, calls that read or
 * write an escaped local, and a store to a local whose address was saved
 * in a global and that a later call reads. */

int printf(const char *, ...);
void *memcpy(void *, const void *, unsigned long);
void *memset(void *, int, unsigned long);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

int global = 1;
int other = 2;
static int *saved;

static int store_both(int *a, int *b)
{
    *a = 1;
    *b = 2;
    return *a; /* 2 when a == b */
}

static int load_twice(int *a, int *b)
{
    int x = *a;
    *b = x + 10;
    int y = *a; /* reloaded: b may be a */
    return x * 100 + y;
}

static int through_local_pointer(int which)
{
    int x = 1, y = 5;
    int *p = which ? &x : &y;
    int a = x;
    *p = 7;
    int b = x;
    return a * 100 + b * 10 + y;
}

static int global_through_pointer(int *q)
{
    global = 1;
    *q = 5;
    return global;
}

static int globals_distinct(void)
{
    global = 3;
    other = 4;
    return global * 10 + other;
}

static void set_to(int *p, int v)
{
    *p = v;
}

static int call_writes_local(void)
{
    int x = 1;
    int before = x;
    set_to(&x, 42);
    return before * 100 + x;
}

static void keep(int *p)
{
    saved = p;
}

static int peek(void)
{
    return *saved;
}

/* x escapes into `saved`: the store of 6 is read by peek(). */
static int saved_local(void)
{
    int x = 5;
    keep(&x);
    x = 6;
    return peek();
}

static int bytes_of_int(void)
{
    int i = 0x01020304;
    unsigned char *c = (unsigned char *)&i;
    int before = i;
    c[0] = 0xff;
    return before == 0x01020304 && i == 0x010203ff;
}

static unsigned union_pun(float f)
{
    union {
        unsigned u;
        float f;
    } x;
    x.u = 0;
    x.f = f;
    return x.u;
}

struct pair {
    int a, b;
};

static int struct_copy(void)
{
    struct pair s = {1, 2}, t;
    t = s;
    s.a = 9;
    int *pb = &s.b;
    *pb = 7;
    struct pair u = t;
    return t.a * 1000 + t.b * 100 + u.a * 10 + s.b;
}

static int memset_after_store(void)
{
    int arr[4];
    arr[1] = 5;
    memset(arr, 0, sizeof arr);
    int z = arr[1];
    arr[2] = 3;
    memcpy(&arr[0], &arr[2], sizeof(int));
    return z * 10 + arr[0];
}

static int overwrite_then_read(int *p)
{
    *p = 1;
    int r = *p;
    *p = 2;
    return r * 10 + *p;
}

int main(void)
{
    int a = 0, b = 0;
    CHECK(store_both(&a, &a) == 2);
    CHECK(store_both(&a, &b) == 1 && b == 2);
    a = 3;
    CHECK(load_twice(&a, &a) == 313);
    a = 3;
    CHECK(load_twice(&a, &b) == 303 && b == 13);
    CHECK(through_local_pointer(1) == 175);
    CHECK(through_local_pointer(0) == 117);
    CHECK(global_through_pointer(&global) == 5);
    CHECK(global_through_pointer(&other) == 1 && other == 5);
    CHECK(globals_distinct() == 34);
    CHECK(call_writes_local() == 142);
    CHECK(saved_local() == 6);
    CHECK(bytes_of_int());
    CHECK(union_pun(1.0f) == 0x3f800000u);
    CHECK(struct_copy() == 1217);
    CHECK(memset_after_store() == 3);
    CHECK(overwrite_then_read(&a) == 12 && a == 2);
    return failures != 0;
}
