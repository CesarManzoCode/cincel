/* GNU attributes before the specifiers of a type name (c-testsuite 00210):
 * the parenthesis of a cast, sizeof or _Alignof is a type name when an
 * attribute starts it, and a parameter list may start with one. */

int printf(const char *, ...);

#define ATTR __attribute__((__noinline__))

static int ATTR forty_two(void)
{
    return 42;
}

static int add(__attribute__((unused)) int unused, int x)
{
    return x + 1;
}

int main(void)
{
    int (*fp)(void) = forty_two;
    int a = ((ATTR int (*)(void))fp)();
    int b = ((int (ATTR *)(void))fp)();
    if (a != 42 || b != 42)
        return 1;
    if (sizeof(__attribute__((unused)) long) != sizeof(long))
        return 2;
    if (_Alignof(__attribute__((unused)) double) != _Alignof(double))
        return 3;
    if (add(0, 1) != 2)
        return 4;
    return 0;
}
