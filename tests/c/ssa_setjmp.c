/* Functions that call setjmp, sigsetjmp or _setjmp are not promoted to
 * SSA under -O1 and stay as at -O0: every local lives in memory, so a
 * local modified between setjmp and longjmp, volatile or not, holds its
 * last value when setjmp returns the second time (C11 7.13.2.1p3 only
 * promises it for volatile ones; cincel promises it for both). Locals
 * changed in a loop around the setjmp and a function without setjmp in
 * the same file, which is promoted, are checked too. */
#include <setjmp.h>
#include <stdio.h>

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static jmp_buf env;

static void jump(int v)
{
    longjmp(env, v);
}

/* Locals modified after setjmp, then longjmp back. */
static int modified_locals(void)
{
    int plain = 1;
    volatile int vol = 1;
    long counter = 0;
    double d = 0.5;
    int r = setjmp(env);
    counter++;
    if (r == 0) {
        plain = 2;
        vol = 2;
        d = 1.5;
        jump(7);
    }
    return (r == 7 && plain == 2 && vol == 2 && counter == 2 && d == 1.5) ? 0 : 1;
}

/* A loop around setjmp: each longjmp re-enters with the updated locals. */
static int loop_around(int n)
{
    int i = 0, sum = 0;
    if (setjmp(env) <= n) {
        sum += i;
        i++;
        if (i <= n)
            jump(i);
    }
    return sum * 100 + i;
}

/* _setjmp and sigsetjmp keep the same rule. */
static int underscore(void)
{
    jmp_buf buf;
    int x = 10;
    if (_setjmp(buf) == 0) {
        x = 20;
        _longjmp(buf, 1);
    }
    return x;
}

static int sig(void)
{
    sigjmp_buf buf;
    int y = 1;
    if (sigsetjmp(buf, 1) == 0) {
        y = 3;
        siglongjmp(buf, 1);
    }
    return y;
}

/* The same shape without setjmp: promoted, and correct. */
static int no_setjmp(int n)
{
    int i = 0, sum = 0;
    while (i <= n) {
        sum += i;
        i++;
    }
    return sum * 100 + i;
}

int main(void)
{
    CHECK(modified_locals() == 0);
    /* sum = 0 + 1 + 2 + 3, i = 4 */
    CHECK(loop_around(3) == 6 * 100 + 4);
    CHECK(underscore() == 20);
    CHECK(sig() == 3);
    CHECK(no_setjmp(3) == 6 * 100 + 4);
    return failures != 0;
}
