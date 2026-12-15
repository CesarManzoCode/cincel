/* __attribute__((visibility("..."))) (CONTRACT 2.1): hidden, protected,
 * internal and default symbols all work inside the program; the dynamic
 * symbol table effect is checked by tests/driver/shared_library.sh. */
int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

__attribute__((visibility("hidden"))) int hidden_fn(void) { return 1; }
__attribute__((visibility("protected"))) int protected_fn(void) { return 2; }
__attribute__((visibility("internal"))) int internal_fn(void) { return 3; }
__attribute__((visibility("default"))) int default_fn(void) { return 4; }

int hidden_var __attribute__((visibility("hidden"))) = 10;
extern int declared_hidden __attribute__((visibility("hidden")));
int declared_hidden = 20;

int main(void)
{
    CHECK(hidden_fn() + protected_fn() + internal_fn() + default_fn() == 10);
    CHECK(hidden_var + declared_hidden == 30);
    int (*p)(void) = hidden_fn;
    CHECK(p() == 1);
    return failures != 0;
}
