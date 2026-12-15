/* __attribute__((constructor)) and __attribute__((destructor)) (CONTRACT
 * 2.1), through .init_array and .fini_array: constructors run before main,
 * those with a priority first and in increasing order; destructors run
 * after main returns, in the reverse order (those without a priority
 * first). A destructor that finds the wrong order ends the program with
 * status 1. */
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

static char order[8];
static int n_order;

__attribute__((constructor)) static void ctor_plain(void) { order[n_order++] = 'c'; }
__attribute__((constructor(102))) static void ctor_102(void) { order[n_order++] = 'b'; }
__attribute__((constructor(101))) static void ctor_101(void) { order[n_order++] = 'a'; }
void ctor_global(void) __attribute__((__constructor__));
void ctor_global(void) { order[n_order++] = 'd'; }

static char fini[4];
static int n_fini;
static int main_done;

static void check_fini(void)
{
    if (!main_done || n_fini != 3 || fini[0] != 'x' || fini[1] != 'y' || fini[2] != 'z')
        _exit(1);
}

__attribute__((destructor(101))) static void dtor_101(void)
{
    fini[n_fini++] = 'z';
    check_fini();
}
__attribute__((destructor(102))) static void dtor_102(void) { fini[n_fini++] = 'y'; }
__attribute__((destructor)) static void dtor_plain(void) { fini[n_fini++] = 'x'; }

int main(void)
{
    CHECK(n_order == 4);
    CHECK(order[0] == 'a' && order[1] == 'b');
    /* Constructors without a priority run after, in an unspecified order. */
    CHECK((order[2] == 'c' && order[3] == 'd') || (order[2] == 'd' && order[3] == 'c'));
    CHECK(n_fini == 0);
    main_done = 1;
    return failures != 0;
}
