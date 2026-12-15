/* Attributes without an effect in cincel (CONTRACT 2.1) are parsed and
 * ignored wherever gcc accepts them: with arguments of any shape, in both
 * spellings, on types, members, declarators, parameters, labels and
 * statements, and in casts. */
int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

__attribute__((format(printf, 1, 2), nonnull(1))) int log_msg(const char *fmt, ...);
int log_msg(const char *fmt, ...) { return fmt[0]; }

static __attribute__((always_inline, __hot__)) inline int fast(int x) { return x + 1; }
__attribute__((noinline, cold, __pure__)) static int slow(int x) { return x - 1; }
__attribute__((const, warn_unused_result, malloc, deprecated("old"))) static int old(void)
{
    return 3;
}

struct __attribute__((may_alias)) alias_ok { int x; };
struct s { int a __attribute__((deprecated)); int b; } __attribute__((__designated_init__));

typedef int __attribute__((unused)) quiet_int;

static int param_attrs(int a __attribute__((unused)), int b __attribute__((nonnull)))
{
    return b;
}

__attribute__((__nothrow__, __leaf__)) static int empty_list(void) __attribute__(());
static int empty_list(void) { return 4; }

int main(void)
{
    __attribute__((unused)) int a = 1;
    quiet_int q = 2;
    CHECK(log_msg("x") == 'x');
    CHECK(fast(1) == 2 && slow(1) == 0 && old() == 3);
    struct alias_ok ao = {5};
    struct s s = {6, 7};
    CHECK(ao.x + s.b == 12);
    CHECK(param_attrs(0, 9) == 9);
    CHECK(empty_list() == 4);
    int (*p)(int) = (__attribute__((noinline)) int (*)(int))fast;
    CHECK(p(2) == 3);
    switch (a) {
    case 1:
        q++;
        __attribute__((fallthrough));
    case 2:
        q++;
    }
    CHECK(q == 4);
done: __attribute__((unused));
    return failures != 0;
}
