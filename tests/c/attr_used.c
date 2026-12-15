/* __attribute__((used)) (CONTRACT 2.1): a static function never referenced
 * is still emitted; here it goes to a section of its own, whose __start_
 * and __stop_ symbols show that it is there. `unused` is accepted. */
int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

__attribute__((used, section("cincel_used_fns"))) static int never_called(int x)
{
    return x * 5;
}

extern char __start_cincel_used_fns[], __stop_cincel_used_fns[];

static int unused_helper(void) __attribute__((unused));
static int unused_helper(void) { return 0; }

int main(void)
{
    int dummy __attribute__((unused)) = 0;
    CHECK(__stop_cincel_used_fns > __start_cincel_used_fns);
    /* Call it through the section: it is the only function there. */
    int (*f)(int) = (int (*)(int))(void *)__start_cincel_used_fns;
    CHECK(f(3) == 15);
    return failures != 0;
}
