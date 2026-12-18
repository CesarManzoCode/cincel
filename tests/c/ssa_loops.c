/* SSA construction under -O1: nested loops whose variables change in
 * several branches, values of every IR type flowing through phi nodes,
 * loops that run zero times, early exits and the && / || / ?: joins that
 * lowering routes through temporary slots. Each result is compared with
 * a value computed by hand. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

/* Three counters updated on different branches of a nested loop. */
static int branches(int n, int *evens_out, int *odds_out)
{
    int evens = 0, odds = 0, total = 0;
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < i; j++) {
            if ((i + j) % 2 == 0)
                evens++;
            else if (j % 3 == 0)
                odds += 2;
            else
                odds--;
            if (j > 5)
                total += j;
            else
                total -= 1;
        }
        if (i % 4 == 0)
            continue;
        total += i;
    }
    *evens_out = evens;
    *odds_out = odds;
    return total;
}

static int branches_ref(int n, int *evens_out, int *odds_out)
{
    volatile int evens = 0, odds = 0, total = 0;
    for (volatile int i = 0; i < n; i++) {
        for (volatile int j = 0; j < i; j++) {
            if ((i + j) % 2 == 0)
                evens = evens + 1;
            else if (j % 3 == 0)
                odds = odds + 2;
            else
                odds = odds - 1;
            if (j > 5)
                total = total + j;
            else
                total = total - 1;
        }
        if (i % 4 == 0)
            continue;
        total = total + i;
    }
    *evens_out = evens;
    *odds_out = odds;
    return total;
}

/* A loop that may run zero times: the value after it is the initial one. */
static long sum_to(long n)
{
    long s = 7;
    for (long k = 1; k <= n; k++)
        s += k;
    return s;
}

/* Break out of two loops at once and use the induction variables after. */
static int find_pair(int target, int *a_out, int *b_out)
{
    int a, b;
    int found = 0;
    for (a = 1; a < 50; a++) {
        for (b = a; b < 50; b++) {
            if (a * b == target && a + b == 20) {
                found = 1;
                goto done;
            }
        }
    }
done:
    if (found) {
        *a_out = a;
        *b_out = b;
    }
    return found;
}

/* do/while and while with the condition changed in the body. */
static unsigned collatz_steps(unsigned x)
{
    unsigned steps = 0;
    while (x != 1) {
        if (x & 1)
            x = 3 * x + 1;
        else
            x /= 2;
        steps++;
    }
    return steps;
}

static int digits(unsigned v)
{
    int n = 0;
    do {
        n++;
        v /= 10;
    } while (v);
    return n;
}

/* Values of each IR type through phi nodes. */
static double mix(int n)
{
    char c = 1;
    short s = 2;
    long long ll = 3;
    float f = 0.5f;
    double d = 0.25;
    long double ld = 1.0L;
    _Bool flag = 0;
    const char *p = "abcdef";
    for (int i = 0; i < n; i++) {
        if (i & 1) {
            c = (char)(c + 1);
            f *= 2.0f;
            p++;
        } else {
            s = (short)(s * 2);
            d += 1.0;
            ld *= 3.0L;
        }
        ll += c;
        flag = !flag;
    }
    return c + s + (double)ll + f + d + (double)ld + flag + *p;
}

/* Joins built by lowering with temporary slots. */
static int joins(int a, int b)
{
    int r = 0;
    for (int i = 0; i < 6; i++) {
        int x = (a > i && b > i) ? i : -i;
        int y = (a == i || b == i) ? 100 : 0;
        r += x + y + (i ? a / i : 0);
    }
    return r;
}

/* A variable assigned in every branch of a chain, then read once. */
static const char *classify(int v)
{
    const char *s;
    if (v < 0)
        s = "negative";
    else if (v == 0)
        s = "zero";
    else if (v < 10)
        s = "small";
    else
        s = "large";
    return s;
}

static int str_eq(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

/* Parameters reassigned inside a loop. */
static int gcd(int a, int b)
{
    while (b) {
        int t = a % b;
        a = b;
        b = t;
    }
    return a;
}

int main(void)
{
    for (int n = 0; n < 30; n += 7) {
        int e1, o1, e2, o2;
        int t1 = branches(n, &e1, &o1);
        int t2 = branches_ref(n, &e2, &o2);
        CHECK(t1 == t2);
        CHECK(e1 == e2);
        CHECK(o1 == o2);
    }
    CHECK(sum_to(0) == 7);
    CHECK(sum_to(-5) == 7);
    CHECK(sum_to(10) == 62);
    int a = 0, b = 0;
    CHECK(find_pair(96, &a, &b) == 1);
    CHECK(a == 8 && b == 12);
    CHECK(find_pair(7, &a, &b) == 0);
    CHECK(collatz_steps(1) == 0);
    CHECK(collatz_steps(27) == 111);
    CHECK(digits(0) == 1);
    CHECK(digits(4294967295u) == 10);
    /* n = 5: c = 3, s = 16, ll = 3+1+2+2+3+3 = 14, f = 2, d = 3.25,
     * ld = 27, flag = 1, *p = 'c' (99) */
    CHECK(mix(5) == 3 + 16 + 14 + 2.0 + 3.25 + 27.0 + 1 + 99);
    CHECK(mix(0) == 1 + 2 + 3 + 0.5 + 0.25 + 1.0 + 0 + 97);
    /* a = 3, b = 1: x = 0, -1, -2, -3, -4, -5 (only i = 0 has both above);
     * y = 100 at i = 1 and i = 3; a / i = 3, 1, 1, 0, 0 for i = 1..5 */
    CHECK(joins(3, 1) == -15 + 200 + 5);
    CHECK(str_eq(classify(-3), "negative"));
    CHECK(str_eq(classify(0), "zero"));
    CHECK(str_eq(classify(9), "small"));
    CHECK(str_eq(classify(10), "large"));
    CHECK(gcd(1071, 462) == 21);
    CHECK(gcd(5, 0) == 5);
    return failures != 0;
}
