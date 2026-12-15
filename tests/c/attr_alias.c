/* __attribute__((alias("target"))) (CONTRACT 2.1): the declared name is
 * another symbol for the target's definition, for functions and variables,
 * global or weak. */
int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

int real_fn(int x) { return x * 3; }
int alias_fn(int x) __attribute__((alias("real_fn")));
int weak_alias_fn(int x) __attribute__((weak, alias("real_fn")));

static int real_static(void) { return 21; }
int exported(void) __attribute__((alias("real_static")));

int real_var = 5;
extern int alias_var __attribute__((alias("real_var")));

int main(void)
{
    CHECK(alias_fn(2) == 6);
    CHECK(weak_alias_fn(3) == 9);
    CHECK(exported() == 21);
    CHECK((void *)alias_fn == (void *)real_fn);
    alias_var = 8;
    CHECK(real_var == 8);
    real_var = 10;
    CHECK(alias_var == 10);
    CHECK(&alias_var == &real_var);
    return failures != 0;
}
