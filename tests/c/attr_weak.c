/* __attribute__((weak)) (CONTRACT 2.1): an undefined weak function or
 * variable has address 0 and the program still links; a weak definition
 * is used when nothing overrides it; weak can be given on the declaration
 * before the definition. */
int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

extern int cincel_missing_fn(int) __attribute__((weak));
extern int cincel_missing_var __attribute__((weak));
__attribute__((weak)) extern long cincel_missing_arr[];

__attribute__((weak)) int weak_fn(void) { return 7; }
int weak_var __attribute__((weak)) = 11;

int later_weak(void) __attribute__((weak));
int later_weak(void) { return 13; }

/* The address of a weak symbol is not known to be nonzero. */
static int (*const fn_ptr)(int) = cincel_missing_fn;

int main(void)
{
    CHECK(cincel_missing_fn == 0);
    CHECK(&cincel_missing_var == 0);
    CHECK(cincel_missing_arr == 0);
    CHECK(fn_ptr == 0);
    if (cincel_missing_fn)
        failures += cincel_missing_fn(1);
    CHECK(weak_fn() == 7);
    CHECK(weak_var == 11);
    weak_var = 12;
    CHECK(weak_var == 12);
    CHECK(later_weak() == 13);
    return failures != 0;
}
