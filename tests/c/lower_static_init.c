/* Static initializers lowered to data with relocations (C11 6.6p7-9,
 * 6.7.9): addresses of objects, functions, string literals and compound
 * literals plus offsets, floating values in every format, and tentative
 * definitions completed at the end of the unit. */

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

int arr[10] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
int *p3 = &arr[3];
int *p5 = arr + 5;
int *p7 = &arr[9] - 2;
int *pend = arr + 10;
char *hello = "hello" + 1;
const char *names[] = {"zero", "one", "two", 0};
char buf[] = "abc";
char *pb = buf + 2;
char exact[3] = "xyz";
char padded[6] = "hi";

struct rec {
    int a;
    int *p;
    const char *n;
    double d;
};
struct rec r = {1, &arr[2], "rec", 2.5};
struct rec recs[2] = {{2, &arr[4], "first", -1.0}, [1].p = &arr[8], [1].a = 3};
int *member_addr = &r.a;
const char **second_name = &names[1];

static int f(void) { return 42; }
int (*fp)(void) = f;
int (*fps[2])(void) = {f, 0};

long addr_as_long = (long)&arr[1];
int *cl = (int[]){7, 8, 9};
struct rec *clr = &(struct rec){5, 0, "lit", 0.5};

float fl = 0.1f;
double dbl = -1.0 / 3;
long double ldbl = 1.0L / 3;
long double ldneg = -2.25L;
long double ldzero = -0.0L;
double huge = 1e308 * 10;
unsigned long long big = 18446744073709551615ull;
short negshort = -2;
_Bool flag = 7;

const int *wide = L"ab";
const unsigned short *u16 = u"xy";

int tent;
int tent2;
int tent2;
int tent_then_def;
int tent_then_def = 11;
static int stat_tent;

_Thread_local int tl_value = 17;
_Thread_local int tl_zero;

static int *self_ref = (int *)&self_ref;

int main(void)
{
    CHECK(*p3 == 3 && *p5 == 5 && *p7 == 7);
    CHECK(pend - arr == 10);
    CHECK(strcmp(hello, "ello") == 0);
    CHECK(strcmp(names[2], "two") == 0 && names[3] == 0);
    CHECK(strcmp(buf, "abc") == 0 && sizeof buf == 4);
    CHECK(*pb == 'c');
    CHECK(exact[0] == 'x' && exact[2] == 'z');
    CHECK(padded[1] == 'i' && padded[2] == 0 && padded[5] == 0);

    CHECK(r.a == 1 && r.p == &arr[2] && strcmp(r.n, "rec") == 0 && r.d == 2.5);
    CHECK(recs[0].a == 2 && *recs[0].p == 4 && strcmp(recs[0].n, "first") == 0);
    CHECK(recs[1].a == 3 && recs[1].p == &arr[8] && recs[1].n == 0 && recs[1].d == 0);
    CHECK(member_addr == &r.a);
    CHECK(strcmp(*second_name, "one") == 0);

    CHECK(fp() == 42 && fps[0]() == 42 && fps[1] == 0);
    CHECK((int *)addr_as_long == &arr[1]);
    CHECK(cl[0] == 7 && cl[2] == 9);
    CHECK(clr->a == 5 && strcmp(clr->n, "lit") == 0 && clr->d == 0.5);

    CHECK(fl == 0.1f);
    CHECK(dbl == -1.0 / 3);
    CHECK(ldbl * 3 > 0.999L && ldbl * 3 < 1.001L);
    CHECK(ldbl == 1.0L / 3);
    CHECK(ldneg == -2.25L);
    CHECK(ldzero == 0 && 1 / ldzero < 0);
    CHECK(huge > 1e308);
    CHECK(big == 18446744073709551615ull);
    CHECK(negshort == -2);
    CHECK(flag == 1);

    CHECK(wide[0] == 'a' && wide[1] == 'b' && wide[2] == 0);
    CHECK(u16[0] == 'x' && u16[1] == 'y' && u16[2] == 0);

    CHECK(tent == 0 && tent2 == 0 && tent_then_def == 11 && stat_tent == 0);
    CHECK(tl_value == 17 && tl_zero == 0);
    CHECK(self_ref == (int *)&self_ref);

    /* Block-scope statics keep their value between calls and may point to
     * other statics. */
    static int counter = 3;
    static int *pc = &counter;
    static const char *fn_name = __func__;
    (*pc)++;
    CHECK(counter == 4);
    CHECK(strcmp(fn_name, "main") == 0);
    CHECK(strcmp(__func__, "main") == 0);
    CHECK(sizeof __func__ == 5);

    return failures != 0;
}
