/* Recursion through the -O0 frame: every call gets its own slots, deep
 * recursion keeps %rsp aligned, and mutual recursion goes through a
 * forward declaration. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static int fib(int n)
{
    return n < 2 ? n : fib(n - 1) + fib(n - 2);
}

static unsigned long fact(unsigned n)
{
    if (n == 0)
        return 1;
    return n * fact(n - 1);
}

static int ackermann(int m, int n)
{
    if (m == 0)
        return n + 1;
    if (n == 0)
        return ackermann(m - 1, 1);
    return ackermann(m - 1, ackermann(m, n - 1));
}

static int is_odd(unsigned n);

static int is_even(unsigned n)
{
    return n == 0 ? 1 : is_odd(n - 1);
}

static int is_odd(unsigned n)
{
    return n == 0 ? 0 : is_even(n - 1);
}

static long depth(long n, long acc)
{
    char pad[24];
    pad[n % 24] = (char)(n & 7);
    if (n == 0)
        return acc;
    return depth(n - 1, acc + pad[n % 24]);
}

static void hanoi(int n, int from, int to, int via, int *moves)
{
    if (n == 0)
        return;
    hanoi(n - 1, from, via, to, moves);
    ++*moves;
    hanoi(n - 1, via, to, from, moves);
}

static int gcd(int a, int b)
{
    return b ? gcd(b, a % b) : a;
}

int main(void)
{
    CHECK(fib(0) == 0);
    CHECK(fib(1) == 1);
    CHECK(fib(20) == 6765);
    CHECK(fact(20) == 2432902008176640000UL);
    CHECK(ackermann(2, 3) == 9);
    CHECK(ackermann(3, 3) == 61);
    CHECK(is_even(100));
    CHECK(is_odd(77));
    CHECK(!is_odd(1000));
    CHECK(depth(10000, 0) == 35000); /* 1250 cycles of 0 + 1 + ... + 7 */
    int moves = 0;
    hanoi(10, 1, 3, 2, &moves);
    CHECK(moves == 1023);
    CHECK(gcd(1071, 462) == 21);
    return failures != 0;
}
