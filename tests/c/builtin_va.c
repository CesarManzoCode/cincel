/* __builtin_va_list, __builtin_va_start, __builtin_va_arg,
 * __builtin_va_end and __builtin_va_copy (CONTRACT 2.6) used directly,
 * without <stdarg.h>: integers, doubles, long doubles and structures past
 * the registers, a copy that restarts, and a va_list passed to vprintf. */
#include <stdio.h>

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

struct big { long a, b, c; };
struct small { int x; float y; };

static long sum(int n, ...)
{
    __builtin_va_list ap, again;
    __builtin_va_start(ap, n);
    __builtin_va_copy(again, ap);
    long s = 0;
    for (int i = 0; i < n; i++)
        s += __builtin_va_arg(ap, long);
    /* The copy starts where ap was when it was copied. */
    for (int i = 0; i < n; i++)
        s += __builtin_va_arg(again, long);
    __builtin_va_end(again);
    __builtin_va_end(ap);
    return s;
}

static double mixed(int n, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i++) {
        s += __builtin_va_arg(ap, int);
        s += __builtin_va_arg(ap, double);
        s += (double)__builtin_va_arg(ap, long double);
        struct big b = __builtin_va_arg(ap, struct big);
        struct small m = __builtin_va_arg(ap, struct small);
        s += b.a + b.b + b.c + m.x + m.y;
    }
    __builtin_va_end(ap);
    return s;
}

static int format(char *buf, size_t size, const char *fmt, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    int r = vsnprintf(buf, size, fmt, ap);
    __builtin_va_end(ap);
    return r;
}

int main(void)
{
    CHECK(sum(10, 1l, 2l, 3l, 4l, 5l, 6l, 7l, 8l, 9l, 10l) == 110);
    struct big b = {1, 2, 3};
    struct small m = {4, 0.5f};
    double r = mixed(3, 1, 0.25, 2.0L, b, m, 1, 0.25, 2.0L, b, m, 1, 0.25, 2.0L, b, m);
    CHECK(r == 3 * (1 + 0.25 + 2.0 + 6 + 4 + 0.5));
    char buf[32];
    CHECK(format(buf, sizeof buf, "%d-%s-%.1f", 7, "x", 1.5) == 7);
    CHECK(buf[0] == '7' && buf[2] == 'x' && buf[6] == '5' && buf[7] == 0);
    CHECK(sizeof(__builtin_va_list) == 24);
    return failures != 0;
}
