/* __attribute__((noreturn)), __attribute__((__noreturn__)) and _Noreturn
 * (CONTRACT 2.1): calls to such a function do not come back, so the code
 * after them is never reached; a non-void function may end with one. */
#include <setjmp.h>
#include <stdlib.h>

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static jmp_buf env;
static int reached_after;

__attribute__((noreturn)) static void leave(int v) { longjmp(env, v); }
static void leave2(int v) __attribute__((__noreturn__));
static void leave2(int v) { longjmp(env, v); }
_Noreturn static void leave3(int v) { longjmp(env, v); }

/* Ends without return: the call does not come back. */
static int pick(int v)
{
    if (v > 0)
        return v;
    leave(7);
}

static int in_expression(int v)
{
    return v ? v : (leave2(8), 0);
}

int main(void)
{
    int r = setjmp(env);
    if (r == 0) {
        leave(1);
        reached_after = 1;
    } else if (r == 1) {
        CHECK(pick(3) == 3);
        pick(0);
        reached_after = 1;
    } else if (r == 7) {
        CHECK(in_expression(4) == 4);
        in_expression(0);
        reached_after = 1;
    } else if (r == 8) {
        leave3(9);
    } else {
        CHECK(r == 9);
        CHECK(!reached_after);
        if (failures)
            return 1;
        exit(0);
    }
    return 2;
}
