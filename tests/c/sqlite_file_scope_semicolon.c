/* With -fpermissive, a ';' alone at file scope is a warning, not an error
 * (tests/c/sqlite_file_scope_semicolon.flags). SQLite's ext/misc/base64.c,
 * base85.c and basexx.c write `SQLITE_EXTENSION_INIT1;` at file scope, and
 * that macro expands to nothing when the extension is built into the
 * library, as in testfixture. Without -fpermissive it stays an error
 * (tests/err/decl_stray_semicolon_file_scope.c). */
#include <stdio.h>

#define EXTENSION_INIT1 /* no-op when built in */
#define EXTENSION_INIT2(v) (void)(v)

EXTENSION_INIT1;
;
static int counter = 3;;
EXTENSION_INIT1;

static int bump(int by) { counter += by; return counter; };

struct pair { int a, b; };;

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

int main(void)
{
    EXTENSION_INIT2(0);
    struct pair p = {1, 2};
    CHECK(bump(4) == 7);
    CHECK(counter == 7);
    CHECK(p.a + p.b == 3);
    return failures != 0;
}
