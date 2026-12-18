/* An array size that has the form of an integer constant expression but
 * breaks C11 6.6p4 when evaluated (here a division by zero) is not a
 * constant expression: in a block the array is a VLA, as in gcc
 * (gcc.c-torture/compile pr79413.c and vla-const-2.c); its size is only
 * computed if the declaration is reached. At file scope it stays an error
 * (tests/err/decl_array_div_zero_file_scope.c). */
int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static int never(int n)
{
    if (n) {
        int a[1 / 0];
        a[0] = n;
        return a[0] + (int)sizeof a;
    }
    return 7;
}

int main(void)
{
    CHECK(never(0) == 7);
    return failures != 0;
}
