/* __extension__ (CONTRACT 2.1): accepted before declarations, expressions,
 * statement expressions and struct members, with no other effect. */
int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

__extension__ typedef long long wide;
__extension__ static wide g = 1;
__extension__ __extension__ int twice = 2;

struct s {
    __extension__ union {
        int i;
        float f;
    };
    int j;
};

int main(void)
{
    __extension__ wide x = 5;
    CHECK(x + g == 6 && twice == 2);
    int y = __extension__ (x * 2);
    CHECK(y == 10);
    int z = __extension__ ({ int t = 3; t + 1; });
    CHECK(z == 4);
    struct s v = {{.i = 7}, 8};
    CHECK(v.i == 7 && v.j == 8);
    CHECK(sizeof(__extension__ 1LL) == 8);
    return failures != 0;
}
