/* GNU spellings of libc and libm functions through __builtin_ beyond the
 * list of CONTRACT 2.6, as gcc.c-torture calls them: each one is a call to
 * the function of the C library. */
#include <stdio.h>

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
    char buf[32];
    CHECK(__builtin_strncmp("abcd", "abce", 3) == 0);
    const char *h = "hello";
    CHECK(__builtin_strchr(h, 'l') == h + 2 && __builtin_strrchr(h, 'l') == h + 3);
    CHECK(__builtin_strstr(h, "ll") == h + 2 && __builtin_strspn(h, "eh") == 2);
    CHECK(__builtin_strcspn(h, "l") == 2 && __builtin_memchr(h, 'o', 5) == h + 4);
    CHECK(__builtin_stpcpy(buf, "ab") == buf + 2 && buf[1] == 'b');
    __builtin_strncpy(buf, "xyz", sizeof buf);
    CHECK(__builtin_strcmp(buf, "xyz") == 0 && buf[31] == 0);
    __builtin_strcat(buf, "1");
    CHECK(__builtin_sprintf(buf + 4, "%d", 42) == 2 && __builtin_strcmp(buf, "xyz1") == 0);
    CHECK(__builtin_snprintf(buf, 4, "%s", "abcdef") == 6 && __builtin_strlen(buf) == 3);
    CHECK(__builtin_mempcpy(buf, "pq", 2) == buf + 2);
    __builtin_bzero(buf, 8);
    CHECK(buf[0] == 0 && buf[7] == 0 && __builtin_bcmp(buf, buf + 1, 4) == 0);
    /* The libm ones (pow, modf, ...) take the same path; tests/run.py
     * links without -lm, so only their prototypes are checked here. */
    _Static_assert(__builtin_types_compatible_p(__typeof__(__builtin_modf(0.5, (double *)0)),
                                                double), "modf");
    _Static_assert(sizeof __builtin_ilogb(1.0) == sizeof(int), "ilogb");
    _Static_assert(sizeof __builtin_powl(1.0L, 2.0L) == sizeof(long double), "powl");
    char *d = __builtin_strdup("dup");
    CHECK(d && __builtin_strcmp(d, "dup") == 0);
    __builtin_free(d);
    __builtin_fprintf(stdout, "%s", "");
    return failures != 0;
}
