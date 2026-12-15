/* The remaining builtins of CONTRACT 2.6: __builtin_offsetof,
 * __builtin_expect, __builtin_unreachable, __builtin_trap (SIGILL),
 * __builtin_abort (SIGABRT), __builtin_exit, __builtin_object_size
 * ((size_t)-1 for kinds 0 and 1, 0 for kinds 2 and 3),
 * __builtin_prefetch (no effect) and __builtin_assume_aligned. */
#include <signal.h>
#include <stddef.h>
#include <sys/wait.h>
#include <unistd.h>

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

struct inner { char c; int arr[4]; };
struct outer { long l; struct inner in[3]; union { short s; double d; } u; };

_Static_assert(__builtin_offsetof(struct outer, l) == 0, "first");
_Static_assert(__builtin_offsetof(struct outer, in) == 8, "array member");
_Static_assert(__builtin_offsetof(struct outer, in[1].arr[2]) == 8 + 20 + 4 + 8, "path");
_Static_assert(__builtin_offsetof(struct outer, u.d) == 8 + 60 + 4, "union member");
_Static_assert(offsetof(struct inner, arr) == 4, "stddef offsetof");

static int classify(int x)
{
    switch (x & 3) {
    case 0: return 10;
    case 1: return 11;
    case 2: return 12;
    case 3: return 13;
    }
    __builtin_unreachable();
}

/* Status of a child that runs `what`. */
static int child_status(int what)
{
    pid_t pid = fork();
    if (pid == 0) {
        if (what == 0)
            __builtin_trap();
        else if (what == 1)
            __builtin_abort();
        else
            __builtin_exit(what);
        _exit(100);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return st;
}

static int evals;
static long once(long v)
{
    evals++;
    return v;
}

int main(void)
{
    volatile long v = 5;
    CHECK(__builtin_expect(v, 0) == 5);
    evals = 0;
    if (__builtin_expect(once(1), 1))
        CHECK(evals == 1);
    else
        failures++;
    CHECK(sizeof(__builtin_expect(1, 1)) == sizeof(long));

    CHECK(classify(6) == 12 && classify(7) == 13);

    int st = child_status(0);
    CHECK(WIFSIGNALED(st) && WTERMSIG(st) == SIGILL);
    st = child_status(1);
    CHECK(WIFSIGNALED(st) && WTERMSIG(st) == SIGABRT);
    st = child_status(42);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 42);

    char buf[10];
    CHECK(__builtin_object_size(buf, 0) == (size_t)-1);
    CHECK(__builtin_object_size(buf, 1) == (size_t)-1);
    CHECK(__builtin_object_size(buf, 2) == 0);
    CHECK(__builtin_object_size(buf, 3) == 0);
    evals = 0;
    CHECK(__builtin_object_size((char *)once(0), 0) == (size_t)-1);
    CHECK(sizeof(__builtin_object_size(buf, 0)) == sizeof(size_t));

    __builtin_prefetch(buf);
    __builtin_prefetch(buf, 1);
    __builtin_prefetch(buf, 0, 3);

    _Alignas(16) double data[4] = {1, 2, 3, 4};
    double *p = __builtin_assume_aligned(data, 16);
    double *q = __builtin_assume_aligned(data + 1, 16, 8);
    CHECK(p == data && p[3] == 4 && q == data + 1 && *q == 2);

    __builtin_exit(failures != 0);
}
