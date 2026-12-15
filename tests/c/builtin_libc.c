/* The builtins of CONTRACT 2.6 that name a libc function: memcpy, memset,
 * memcmp, memmove, strlen, strcmp, strcpy, printf, puts, putchar, malloc,
 * free, abs, labs and llabs. Each behaves as the libc function and needs
 * no declaration. */
static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            __builtin_printf("%s:%d: %s\n", __FILE__, __LINE__, #c);           \
            failures++;                                                        \
        }                                                                      \
    } while (0)

int main(void)
{
    char a[16], b[16];
    __builtin_memset(a, 'x', sizeof a);
    CHECK(a[0] == 'x' && a[15] == 'x');
    __builtin_strcpy(a, "hello");
    CHECK(__builtin_strlen(a) == 5 && a[5] == 0 && a[6] == 'x');
    CHECK(__builtin_strcmp(a, "hello") == 0);
    CHECK(__builtin_strcmp(a, "help") < 0 && __builtin_strcmp("b", "a") > 0);
    void *r = __builtin_memcpy(b, a, 6);
    CHECK(r == b && __builtin_memcmp(a, b, 6) == 0);
    b[4] = 'p';
    CHECK(__builtin_memcmp(a, b, 6) < 0);
    __builtin_memmove(a + 1, a, 5);
    CHECK(__builtin_memcmp(a, "hhello", 6) == 0);
    __builtin_memmove(a, a + 1, 5);
    CHECK(__builtin_memcmp(a, "helloo", 6) == 0);

    int *p = __builtin_malloc(10 * sizeof(int));
    CHECK(p != 0);
    for (int i = 0; i < 10; i++)
        p[i] = i * i;
    CHECK(p[9] == 81);
    __builtin_free(p);

    volatile int i = -5;
    volatile long l = -6;
    volatile long long ll = -7;
    CHECK(__builtin_abs(i) == 5 && __builtin_labs(l) == 6 && __builtin_llabs(ll) == 7);
    CHECK(sizeof(__builtin_labs(l)) == sizeof(long) && sizeof(__builtin_abs(i)) == sizeof(int));

    int n = __builtin_printf("%s %d\n", "printf", 42);
    CHECK(n == 10);
    CHECK(__builtin_puts("puts") >= 0);
    CHECK(__builtin_putchar('c') == 'c');
    __builtin_putchar('\n');
    return failures != 0;
}
