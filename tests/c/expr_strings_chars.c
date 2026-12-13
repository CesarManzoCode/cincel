/* String literals and character constants (C11 6.4.4.4, 6.4.5):
 * concatenation of adjacent literals, mixing a prefixed literal with
 * unprefixed ones, the types and values of wide and Unicode character
 * constants, multi-character constants, escapes, and __func__. */

int printf(const char *, ...);
int strcmp(const char *, const char *);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static const char *who(void)
{
    return __func__;
}

int main(void)
{
    CHECK(strcmp("con" "cat" "enated", "concatenated") == 0);
    CHECK(sizeof(L"a" "b") == 3 * sizeof(int));
    CHECK(sizeof("a" L"b") == 3 * sizeof(int));
    CHECK(sizeof(u"x" "yz") == 4 * 2);
    CHECK(sizeof(U"x" "y") == 3 * 4);
    CHECK(sizeof(u8"é") == 3);
    const int *w = L"wx" "yz";
    CHECK(w[0] == 'w' && w[3] == 'z' && w[4] == 0);

    CHECK(sizeof 'a' == sizeof(int));
    CHECK(sizeof L'a' == sizeof(int));
    CHECK(sizeof u'a' == 2 && sizeof U'a' == 4);
    CHECK(L'\xffffffff' == -1); /* wchar_t is int */
    CHECK(u'\xffff' == 65535 && U'\U0010FFFF' == 0x10FFFF);
    CHECK(u'é' == 0xe9);
    CHECK('\377' == -1); /* plain char is signed */
    CHECK('ab' == ('a' << 8 | 'b'));
    CHECK('\n' == 10 && '\0' == 0 && '\x41' == 'A' && '\101' == 'A');
    CHECK("\x41\102"[1] == 'B');

    CHECK(strcmp(__func__, "main") == 0);
    CHECK(sizeof __func__ == 5);
    CHECK(strcmp(who(), "who") == 0);
    return failures != 0;
}
