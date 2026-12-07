/* sizeof and _Alignof (C11 6.5.3.4): of types and expressions, of string
 * literals and arrays (no decay), of VLAs evaluated at run time, of
 * expressions that are not evaluated, and __alignof__ of an object. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

struct s {
    char c;
    double d;
};

static unsigned long vla_size(int n, int m)
{
    int a[n][m];
    return sizeof a + sizeof a[0];
}

static unsigned long vla_type_size(int n)
{
    return sizeof(char[n][3]);
}

int main(void)
{
    CHECK(sizeof(char) == 1 && sizeof(short) == 2 && sizeof(int) == 4 &&
          sizeof(long) == 8 && sizeof(long long) == 8 && sizeof(void *) == 8);
    CHECK(sizeof(float) == 4 && sizeof(double) == 8 && sizeof(long double) == 16);
    CHECK(sizeof(struct s) == 16 && _Alignof(struct s) == 8);
    CHECK(_Alignof(char) == 1 && _Alignof(long double) == 16);
    CHECK(sizeof "abc" == 4 && sizeof L"abc" == 16 && sizeof u"ab" == 6 &&
          sizeof U"a" == 8 && sizeof u8"ab" == 3);
    CHECK(sizeof("ab" "cd") == 5);

    int arr[7];
    CHECK(sizeof arr == 28 && sizeof arr / sizeof arr[0] == 7);
    CHECK(sizeof(arr + 0) == 8);
    CHECK(sizeof &arr == 8);

    int x = 1;
    CHECK(sizeof(x++) == 4 && x == 1); /* not evaluated */
    CHECK(sizeof(char) * 3 == 3);
    CHECK(sizeof(int[3][5]) == 60);

    CHECK(vla_size(3, 5) == 60 + 20);
    CHECK(vla_type_size(4) == 12);
    int n = 6;
    CHECK(_Alignof(int[n]) == 4);

    _Alignas(32) char aligned[4];
    CHECK(__alignof__(aligned) == 32);
    CHECK(((unsigned long)aligned & 31) == 0);
    CHECK(__alignof__(x) == 4);
    return failures != 0;
}
