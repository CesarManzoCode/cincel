/* _Thread_local: initialized (.tdata) and zero (.tbss) objects of this
 * unit, reached with local-exec, one of them declared extern before its
 * definition; arrays and members, addresses taken and passed around, and
 * one copy per thread, each starting from the initial image. errno (the
 * C library's thread-local state) still works next to ours. Initial-exec
 * access to an object of another unit is in tests/driver/abi_interop.sh. */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <threads.h>

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

_Thread_local int counter = 5;
static _Thread_local long zeroed;
_Thread_local int table[8] = {1, 2, 3, 4, 5, 6, 7, 8};
static _Thread_local struct { char tag; double value; } rec = {'r', 2.5};
_Thread_local char big[100000];
extern _Thread_local int declared_later;

static int *counter_addr(void)
{
    return &counter;
}

static int bump(void)
{
    zeroed += 10;
    table[3] += counter;
    rec.value *= 2;
    big[99999]++;
    return ++counter + declared_later;
}

static int worker(void *arg)
{
    int id = (int)(long)arg;
    /* a new thread starts from the initial images */
    if (counter != 5 || zeroed != 0 || table[3] != 4 || rec.tag != 'r' || rec.value != 2.5 ||
        big[99999] != 0 || declared_later != 3)
        return -1;
    for (int k = 0; k < id; k++)
        bump();
    if (counter != 5 + id || zeroed != 10L * id || big[99999] != id)
        return -2;
    if (counter_addr() != &counter)
        return -3;
    return counter * 100 + (int)zeroed;
}

_Thread_local int declared_later = 3;

int main(void)
{
    CHECK(counter == 5 && zeroed == 0 && table[0] == 1 && table[7] == 8);
    CHECK(rec.tag == 'r' && rec.value == 2.5);
    CHECK(bump() == 6 + 3);
    CHECK(counter == 6 && zeroed == 10 && table[3] == 4 + 5 && rec.value == 5.0);
    int *p = counter_addr();
    *p = 40;
    CHECK(counter == 40);
    int *q = &table[2];
    q[1] = -1;
    CHECK(table[3] == -1);

    thrd_t t[4];
    for (int k = 0; k < 4; k++)
        CHECK(thrd_create(&t[k], worker, (void *)(long)(k + 1)) == thrd_success);
    for (int k = 0; k < 4; k++) {
        int r = 0;
        CHECK(thrd_join(t[k], &r) == thrd_success);
        CHECK(r == (5 + k + 1) * 100 + 10 * (k + 1));
    }
    /* the main thread's copies did not change */
    CHECK(counter == 40 && zeroed == 10 && table[3] == -1 && big[99999] == 1);

    errno = 0;
    CHECK(strtol("99999999999999999999999", NULL, 10) == 9223372036854775807L);
    CHECK(errno == ERANGE);

    if (failures)
        printf("%d failures\n", failures);
    return failures != 0;
}
