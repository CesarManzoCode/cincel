/* Declarators of any shape (C11 6.7.6) and abstract declarators in type
 * names (6.7.7), checked through their sizes and compatible types. */
#define SAME(a, b) __builtin_types_compatible_p(a, b)

/* Pointer to a function returning a pointer to an array of 3 int. */
int (*(*fp)(void))[3];
_Static_assert(SAME(__typeof__(fp), int (*(*)(void))[3]), "fp");
_Static_assert(sizeof(*(*fp)()) == 12, "the array fp points to");

/* Array of 2 pointers to functions taking int and returning a pointer to an
 * array of 4 pointers to char. */
char *(*(*x[2])(int))[4];
_Static_assert(sizeof x == 16, "x");
_Static_assert(sizeof(*(*x[0])(0)) == 32, "the array behind x");
_Static_assert(SAME(__typeof__(x[1]), char *(*(*)(int))[4]), "element of x");

/* A function returning a pointer to a function, like signal. */
void (*signal_like(int, void (*)(int)))(int);
_Static_assert(SAME(__typeof__(signal_like), void (*(int, void (*)(int)))(int)), "signal");

typedef void handler_t(int);
handler_t *signal_like(int, handler_t *);

typedef int A[2][3];
A a2;
_Static_assert(sizeof(A) == 24 && sizeof a2[1] == 12 && sizeof a2[1][2] == 4, "A");

int (*pa)[5];
_Static_assert(sizeof *pa == 20 && sizeof pa == 8, "pointer to array");

const int *const *volatile cpp;
_Static_assert(SAME(__typeof__(cpp), const int *const *volatile), "qualified pointers");

int (*apf[4])(double);
_Static_assert(sizeof apf == 32, "array of function pointers");

int ((((parens))));
_Static_assert(SAME(__typeof__(parens), int), "redundant parentheses");

/* Parameters: arrays and functions become pointers. */
int takes(int a[10], int f(char), int m[][4], int [static 3], const int [const 2]);
_Static_assert(SAME(__typeof__(takes),
                    int (int *, int (*)(char), int (*)[4], int *, const int *const)),
               "parameter adjustment");

/* In a parameter list a typedef name in parentheses is a parameter type. */
typedef int T;
int g(T);
int h(int (T));
_Static_assert(SAME(__typeof__(g), int (int)), "g");
_Static_assert(SAME(__typeof__(h), int (int (*)(int))), "h");

/* A function without prototype is compatible with a matching prototype. */
int old();
int old(int, char *);
_Static_assert(SAME(__typeof__(old), int (int, char *)), "composite type");

int variadic(const char *, ...);
_Static_assert(!SAME(__typeof__(variadic), int (const char *)), "variadic differs");

/* Type names. */
_Static_assert(sizeof(int (*)[3]) == 8 && sizeof(int *[3]) == 24, "type names");
_Static_assert(sizeof(char (*(*)[2])(void)) == 8, "pointer to array of function pointers");
_Static_assert(_Generic((int (*)[3])0, int (*)[3]: 1, default: 0), "_Generic on a type name");
__typeof__(int[4]) t4;
_Static_assert(sizeof t4 == 16, "typeof of a type name");
__typeof__(t4[0] + 1L) tl;
_Static_assert(sizeof tl == 8, "typeof of an expression");

/* Several declarators share the specifiers but not the derivations. */
int i1, *p1, a1[3], f1(void), (*pf1)(void);
_Static_assert(sizeof i1 == 4 && sizeof p1 == 8 && sizeof a1 == 12, "declarator list");
_Static_assert(SAME(__typeof__(f1), int (void)) && SAME(__typeof__(pf1), int (*)(void)), "");

int main(void)
{
    return 0;
}
