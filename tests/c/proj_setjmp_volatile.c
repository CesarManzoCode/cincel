/* setjmp/longjmp as Lua (_setjmp/_longjmp for its errors), libpng
 * (setjmp(png_jmpbuf(p)) around every call) and the xz test harness use
 * them: volatile locals keep the values written between setjmp and
 * longjmp, unmodified locals keep theirs, longjmp(env, 0) returns 1, nested
 * protected calls unwind to the innermost buffer, and sigsetjmp with a
 * saved mask restores the signal mask. */
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

/* A protected call in the style of Lua's luaD_rawrunprotected: a chain of
 * jump buffers, the innermost one active. */
struct longjmp_link {
    struct longjmp_link *previous;
    jmp_buf b;
    volatile int status;
};

static struct longjmp_link *error_jmp;

static void throw_error(int code)
{
    error_jmp->status = code;
    _longjmp(error_jmp->b, 1);
}

typedef void (*protected_fn)(void *);

static int run_protected(protected_fn f, void *ud)
{
    struct longjmp_link lj;
    lj.status = 0;
    lj.previous = error_jmp;
    error_jmp = &lj;
    if (_setjmp(lj.b) == 0)
        f(ud);
    error_jmp = lj.previous;
    return lj.status;
}

static void inner(void *ud)
{
    (*(int *)ud)++;
    throw_error(7);
}

static void outer(void *ud)
{
    int *count = ud;
    int st = run_protected(inner, count);
    CHECK(st == 7);
    (*count)++;
    throw_error(9);
}

static void deep(int n, jmp_buf env)
{
    char pad[256];
    memset(pad, n, sizeof pad);
    if (n == 0)
        longjmp(env, 0);
    deep(n - 1, env);
    CHECK(pad[0] == (char)n);
}

static sigjmp_buf sig_env;

int main(void)
{
    jmp_buf env;
    volatile int v = 1;
    volatile long long vl = 10;
    volatile double vd = 0.5;
    int unchanged = 42;
    volatile int r = -1;
    /* Only the forms C11 7.13.1.1p4 allows: whole controlling expression of
     * a switch or if, or compared with a constant. */
    switch (setjmp(env)) {
    case 0:
        v = 2;
        vl = 0x123456789abcLL;
        vd = 2.25;
        longjmp(env, 5);
    case 5:
        r = 5;
        break;
    default:
        r = 99;
        break;
    }
    CHECK(r == 5);
    CHECK(v == 2);
    CHECK(vl == 0x123456789abcLL);
    CHECK(vd == 2.25);
    CHECK(unchanged == 42);

    /* longjmp with 0 makes setjmp return 1, through many frames. */
    volatile int rounds = 0;
    if (setjmp(env) == 1)
        r = 1;
    rounds++;
    if (rounds == 1)
        deep(20, env);
    CHECK(r == 1);
    CHECK(rounds == 2);

    /* Nested protected calls. */
    int count = 0;
    CHECK(run_protected(outer, &count) == 9);
    CHECK(count == 2);
    CHECK(error_jmp == NULL);

    /* sigsetjmp(env, 1) saves the mask; siglongjmp restores it. */
    sigset_t block, now;
    sigemptyset(&block);
    sigaddset(&block, SIGUSR1);
    volatile int phase = 0;
    if (sigsetjmp(sig_env, 1) == 0) {
        phase = 1;
        sigprocmask(SIG_BLOCK, &block, NULL);
        siglongjmp(sig_env, 3);
    }
    CHECK(phase == 1);
    sigprocmask(SIG_BLOCK, NULL, &now);
    CHECK(!sigismember(&now, SIGUSR1));

    return failures != 0;
}
