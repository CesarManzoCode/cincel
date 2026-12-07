/* Strings: literals in .rodata, character arrays initialized from them,
 * hand-written string functions over char and unsigned char, the libc's
 * string functions, and output through printf and putchar. */
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static const char *names[] = {"cero", "uno", "dos", "tres"};
static char buffer[64] = "inicial";

static unsigned long my_strlen(const char *s)
{
    const char *p = s;
    while (*p)
        p++;
    return (unsigned long)(p - s);
}

static void reverse(char *s)
{
    unsigned long n = my_strlen(s);
    for (unsigned long i = 0; i < n / 2; i++) {
        char t = s[i];
        s[i] = s[n - 1 - i];
        s[n - 1 - i] = t;
    }
}

static int my_strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

static void to_upper(char *s)
{
    for (; *s; s++)
        if (*s >= 'a' && *s <= 'z')
            *s = (char)(*s - 'a' + 'A');
}

int main(void)
{
    char word[] = "cincel";
    CHECK(sizeof word == 7);
    CHECK(my_strlen(word) == 6);
    reverse(word);
    CHECK(strcmp(word, "lecnic") == 0);
    CHECK(my_strcmp("abc", "abd") < 0);
    CHECK(my_strcmp("b", "abc") > 0);
    CHECK(my_strcmp("\xff", "a") > 0);
    CHECK(my_strcmp(names[2], "dos") == 0);
    CHECK(strlen(buffer) == 7);
    strcat(buffer, "+mas");
    CHECK(strcmp(buffer, "inicial+mas") == 0);
    char copy[16];
    memcpy(copy, "0123456789", 11);
    CHECK(copy[9] == '9' && copy[10] == 0);
    memset(copy, 'z', 3);
    CHECK(strncmp(copy, "zzz3", 4) == 0);
    CHECK("abc"[1] == 'b');
    CHECK(sizeof "abc" == 4);
    to_upper(word);
    CHECK(strcmp(word, "LECNIC") == 0);
    for (int i = 0; i < 4; i++)
        printf("%d=%s%c", i, names[i], i == 3 ? '\n' : ' ');
    printf("[%s] [%5s] [%-5s|]\n", word, "ab", "cd");
    for (const char *p = "fin"; *p; p++)
        putchar(*p);
    putchar('\n');
    return failures != 0;
}
