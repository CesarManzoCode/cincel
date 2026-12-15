/* __asm__("name") labels (CONTRACT 2.1): the symbol emitted for a function
 * or variable is the label, not the C name, both where it is defined and
 * where it is used. */
int printf(const char *, ...);
int puts_by_other_name(const char *) __asm__("puts");

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

/* Defined under one name, reached under another. */
int answer(void) __asm__("cincel_answer_sym");
int answer(void) { return 42; }
int via_symbol(void) __asm__("cincel_answer_sym");

int counter __asm__("cincel_counter_sym") = 3;
extern int counter_alias __asm__("cincel_counter_sym");

static int hidden_static(int x) __asm__("cincel_static_sym");
static int hidden_static(int x) { return x + 1; }

int main(void)
{
    CHECK(answer() == 42);
    CHECK(via_symbol() == 42);
    CHECK(answer == via_symbol);
    counter_alias = 9;
    CHECK(counter == 9);
    CHECK(&counter == &counter_alias);
    CHECK(hidden_static(1) == 2);
    CHECK(puts_by_other_name("asm label") >= 0);
    return failures != 0;
}
