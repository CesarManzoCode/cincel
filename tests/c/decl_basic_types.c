/* Sizes, alignments and signedness of the basic types (ABI 3.1.2) and of
 * the types of constants (C11 6.4.4). */

_Static_assert(sizeof(_Bool) == 1 && sizeof(char) == 1, "char");
_Static_assert(sizeof(short) == 2 && _Alignof(short) == 2, "short");
_Static_assert(sizeof(int) == 4 && sizeof(long) == 8 && sizeof(long long) == 8, "ints");
_Static_assert(sizeof(void *) == 8 && sizeof(int (*)(void)) == 8, "pointers");
_Static_assert((char)-1 < 0, "char is signed");
_Static_assert((unsigned char)-1 == 255, "unsigned char");
_Static_assert((_Bool)256 == 1, "_Bool conversion");

/* Every order of the specifiers names the same type. */
_Static_assert(__builtin_types_compatible_p(unsigned long long int, long int unsigned long), "");
_Static_assert(__builtin_types_compatible_p(short, signed short int), "");
_Static_assert(__builtin_types_compatible_p(long double, double long), "");
_Static_assert(!__builtin_types_compatible_p(char, signed char), "char is distinct");
_Static_assert(!__builtin_types_compatible_p(long, long long), "long is distinct");
int const typedef ci_t;
_Static_assert(__builtin_types_compatible_p(ci_t, const int), "typedef in the middle");

/* Types of integer constants (6.4.4.1p5). */
_Static_assert(sizeof(2147483647) == 4, "int");
_Static_assert(sizeof(2147483648) == 8, "decimal goes to long");
_Static_assert(sizeof(0x80000000) == 4 && 0x80000000 > 0, "hex goes to unsigned int");
_Static_assert(sizeof(1u) == 4 && sizeof(1ul) == 8 && sizeof(1ll) == 8, "suffixes");
_Static_assert(0xFFFFFFFFFFFFFFFF > 0, "hex unsigned long");
_Static_assert(sizeof('a') == 4 && sizeof(L'a') == 4 && sizeof(u'a') == 2, "char constants");
_Static_assert(sizeof("abc") == 4 && sizeof(L"ab") == 12 && sizeof(u"ab") == 6, "strings");
_Static_assert(sizeof(u8"é") == 3, "u8 string");
_Static_assert('\377' == -1, "plain char constant is int with char value");

/* Integer constant expressions (6.6). */
_Static_assert(-1 < 0u == 0, "usual arithmetic conversions");
_Static_assert((1 ? 2 : 3) == 2 && (0 || 5) == 1, "conditional and logical");
_Static_assert((int)3.9 == 3, "cast of a floating constant");
_Static_assert(-7 / 2 == -3 && -7 % 2 == -1, "division truncates");
_Static_assert((-8 >> 1) == -4, "arithmetic shift");
_Static_assert(sizeof(int[3][4]) == 48, "sizeof of an array type");

int main(void)
{
    return 0;
}
