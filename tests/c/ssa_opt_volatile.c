/* volatile under the -O1 optimizer: every volatile access is kept and
 * none is reused or forwarded. Two threads hand a token back and forth
 * through volatile flags polled in loops; if any of those loads were
 * merged with an earlier one or hoisted out of its loop, a thread would
 * spin forever and the test would time out. Volatile locals keep their
 * stores and loads in order, and a volatile store is never the value of
 * a later load. */
#include <pthread.h>

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

#define ROUNDS 1000

static volatile int turn;    /* 0: main's turn, 1: the worker's */
static volatile int counter; /* incremented by both, in turns */

static void *worker(void *arg)
{
    (void)arg;
    for (int k = 0; k < ROUNDS; k++) {
        while (turn != 1)
            ;
        int c = counter;
        counter = c + 1;
        turn = 0;
    }
    return 0;
}

static int ping_pong(void)
{
    pthread_t t;
    if (pthread_create(&t, 0, worker, 0) != 0)
        return -1;
    for (int k = 0; k < ROUNDS; k++) {
        while (turn != 0)
            ;
        int c = counter;
        counter = c + 1;
        turn = 1;
    }
    while (turn != 0)
        ;
    pthread_join(t, 0);
    return counter;
}

static int volatile_local(int n)
{
    volatile int v = n;
    int a = v;
    v = a + 1;
    int b = v;
    v = 7;
    v = 8;
    int c = v;
    return a * 100 + b * 10 + c;
}

static int volatile_through_pointer(void)
{
    int x = 1;
    volatile int *p = &x;
    *p = 2;
    int a = *p;
    *p = 3;
    return a * 10 + x;
}

static int volatile_dead_looking(void)
{
    volatile int v = 0;
    for (int i = 0; i < 5; i++)
        v = v + i;
    return v;
}

int main(void)
{
    CHECK(ping_pong() == 2 * ROUNDS);
    CHECK(volatile_local(4) == 458);
    CHECK(volatile_through_pointer() == 23);
    CHECK(volatile_dead_looking() == 10);
    return failures != 0;
}
