/* Scopes and name spaces (C11 6.2.1, 6.2.3): typedef names shadowed by
 * objects, tags declared again in inner blocks, the scopes of for and of
 * parameters, and labels in their own name space. */

typedef int T;

int scope_test(int param)
{
    T a = 1;
    {
        int T = 2; /* an object now hides the typedef */
        a += T;
    }
    {
        typedef char T;
        _Static_assert(sizeof(T) == 1, "inner typedef");
    }
    _Static_assert(sizeof(T) == 4, "outer typedef again");

    struct tag { int x; } s1 = {0};
    {
        struct tag { char c[10]; } s2;
        _Static_assert(sizeof s2 == 10, "inner tag");
        (void)s2;
    }
    _Static_assert(sizeof(struct tag) == 4, "outer tag again");
    {
        struct tag; /* a new incomplete type that hides the outer one */
        struct tag *p = 0;
        struct tag { double d; };
        _Static_assert(sizeof *p == 8, "completed inner tag");
    }

    for (int i = 0; i < 1; i++) {
        int i = 5; /* the body is a block inside the scope of the for */
        (void)i;
    }
    for (int i = 0, j = 1; i < j; i++)
        ;

    enum { E1 = 3 };
    int arr[E1];
    _Static_assert(sizeof arr == 12, "enum constant in a block");
    (void)arr;

    /* Labels have their own name space. */
    goto T;
T:
    a += param;

    /* A struct member may share a name with anything else. */
    struct named { int T; int scope_test; } n = {1, 2};
    return a + s1.x + n.T;
}

/* A parameter list has its own scope. */
int proto_scope(int T, int arr[T]);
T after_proto;

/* The parameters of a definition are in the outermost block of the body. */
int body_scope(int x)
{
    {
        int x = 3; /* an inner block may hide a parameter */
        (void)x;
    }
    return x;
}

int main(void)
{
    return 0;
}
