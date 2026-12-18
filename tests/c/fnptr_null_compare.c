/* A null pointer constant written ((void *)0), as NULL is, compares with a
 * pointer to a function (C11 6.5.9p2); Lua, bzip2, libpng, xz and pcre2
 * do `k != NULL` on function pointers. */
#include <stddef.h>
int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

typedef int (*KFunction)(int, long);

static int cont(int a, long b) { return a + (int)b; }

static int call(KFunction k, int a)
{
    if (k != NULL && a > 0)
        return k(a, 1);
    return k == NULL ? -1 : 0;
}

int main(void)
{
    KFunction k = cont;
    void (*const none)(void) = NULL;
    CHECK(call(k, 2) == 3);
    CHECK(call(NULL, 2) == -1);
    CHECK(call(k, 0) == 0);
    CHECK(none == NULL && NULL == none && !(none != (void *)0));
    CHECK((void *)0 != k && k != 0);
    return failures != 0;
}
