/* Linkage and redeclaration (C11 6.2.2, 6.7p3-4), tentative definitions
 * (6.9.2), composite types (6.2.7) and K&R definitions (6.9.1). */

int t1;
int t1;
int t1 = 5;
extern int t1;
int t1;

static int s1;
extern int s1; /* keeps internal linkage */

static int sf(void);
int sf(void); /* a function without storage class takes the earlier linkage */
static int sf(void)
{
    return 0;
}

int arr[];
int arr[4];
_Static_assert(sizeof arr == 16, "composite of an array of unknown size");

int lonely[]; /* becomes int lonely[1] at the end */

int fn();
int fn(int, char *);
int fn(int a, char *b)
{
    return a + (b != 0);
}

typedef int I;
typedef int I; /* allowed in C11 with the same type */

int kr(a, b)
    int a;
    long b;
{
    return a + (int)b;
}
int kr(int, long);

int kr_promoted(c, f)
    char c;
    float f;
{
    return c + (int)f;
}
int kr_promoted(int, double);

int kr_empty()
{
    return 0;
}
int kr_empty(void);

inline int il(void)
{
    return 1;
}

_Noreturn void nr(void);
void nr(void);
__attribute__((noreturn)) void nr2(void);

_Thread_local int tl;
static _Thread_local int tl2;
extern _Thread_local int tl;

int asm_named __asm__("cincel_asm_named") = 3;
extern int asm_named;

struct s;
struct s *ps;
struct s { int x; };
struct s complete_later;

const volatile int cv = 1;
extern const volatile int cv;

void block_scope(void)
{
    extern int t1;
    int local;
    {
        extern int s1; /* the file-scope s1, internal */
        extern int fn(int, char *);
        int (*p)(int, char *) = fn;
        (void)p;
    }
    static int st = 3;
    extern int later_defined;
    (void)local;
    (void)st;
}

int later_defined = 7;

void use_func_before_block(void)
{
    int sf_local(void);
    {
        int t1 = 1; /* shadows the file-scope t1 */
        (void)t1;
    }
}

int main(void)
{
    return 0;
}
