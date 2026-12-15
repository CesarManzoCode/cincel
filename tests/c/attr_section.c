/* __attribute__((section("name"))) (CONTRACT 2.1): functions and variables
 * go to the named section. A section named like a C identifier gets the
 * __start_ and __stop_ symbols of the linker, which bound everything placed
 * in it. */
int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

struct entry { const char *name; int value; };

#define ENTRY(n, v) \
    static const struct entry entry_##n __attribute__((section("cincel_table"), used)) = {#n, v}

ENTRY(one, 1);
ENTRY(two, 2);
ENTRY(three, 3);

extern const struct entry __start_cincel_table[], __stop_cincel_table[];

int counter __attribute__((section("cincel_vars"))) = 40;
static int zeroed[4] __attribute__((section("cincel_zero")));
extern int __start_cincel_vars[], __stop_cincel_vars[];

__attribute__((section("cincel_code"))) int in_code(int x) { return x + 2; }
extern char __start_cincel_code[], __stop_cincel_code[];

int main(void)
{
    int n = (int)(__stop_cincel_table - __start_cincel_table);
    CHECK(n == 3);
    int sum = 0;
    for (const struct entry *e = __start_cincel_table; e < __stop_cincel_table; e++)
        sum += e->value;
    CHECK(sum == 6);

    CHECK(__start_cincel_vars == &counter && __stop_cincel_vars == &counter + 1);
    counter++;
    CHECK(counter == 41);
    zeroed[3] = 1;
    CHECK(zeroed[0] == 0 && zeroed[3] == 1);

    CHECK(in_code(1) == 3);
    CHECK((char *)(void *)in_code >= __start_cincel_code &&
          (char *)(void *)in_code < __stop_cincel_code);
    return failures != 0;
}
