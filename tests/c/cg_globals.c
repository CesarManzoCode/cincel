/* Static data in the generated assembly: .data, .rodata and .bss objects,
 * relocations to objects, functions and string literals with addends,
 * block-scope statics that keep their value, externally visible objects
 * reached through the GOT, a weak undefined reference, a constructor that
 * runs before main, and aliases. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

int counter = 5;
long zeroed[100];
static const short table[] = {1, -1, 300, -300};
static int arr[10] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
int *ptr_mid = &arr[3];
int *ptr_end = &arr[9] - 2;
const char *greeting = "hola" + 1;
static const char *const words[] = {"uno", "dos"};
unsigned char bytes[5] = {255, 0, 128, 7};
long long wide_init = -2;
struct pair {
    char c;
    long l;
    int *p;
} pairs[2] = {{'a', 1, &counter}, {'b', -1, 0}};

int extern_missing(void) __attribute__((weak));

static int ctor_ran;

__attribute__((constructor)) static void init_first(void)
{
    ctor_ran = 42;
}

int real_value(void)
{
    return 77;
}

int alias_value(void) __attribute__((alias("real_value")));

static int next_id(void)
{
    static int id = 100;
    return id++;
}

int main(void)
{
    CHECK(counter == 5);
    counter += 2;
    CHECK(counter == 7);
    CHECK(zeroed[0] == 0 && zeroed[99] == 0);
    zeroed[50] = 9;
    CHECK(zeroed[50] == 9);
    CHECK(table[2] == 300 && table[3] == -300);
    CHECK(*ptr_mid == 3);
    CHECK(*ptr_end == 7);
    CHECK(greeting[0] == 'o' && greeting[3] == 0);
    CHECK(words[1][2] == 's');
    CHECK(bytes[0] == 255 && bytes[2] == 128 && bytes[4] == 0);
    CHECK(wide_init == -2);
    CHECK(pairs[0].p == &counter && *pairs[0].p == 7);
    CHECK(pairs[1].c == 'b' && pairs[1].l == -1 && pairs[1].p == 0);
    CHECK(extern_missing == 0);
    CHECK(ctor_ran == 42);
    CHECK(alias_value() == 77);
    CHECK(next_id() == 100);
    CHECK(next_id() == 101);
    CHECK(next_id() == 102);
    return failures != 0;
}
