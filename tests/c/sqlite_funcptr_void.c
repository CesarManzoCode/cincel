/* With -fpermissive, a function pointer converts to and from void * without
 * a cast (a warning there; an error otherwise, C11 6.5.16.1p1), and the
 * value survives the round trip. SQLite needs it with its default
 * configuration: MFUNCTION in func.c stores the math function (xCeil, ...)
 * in the void *pUserData of a static FuncDef table when
 * SQLITE_ENABLE_MATH_FUNCTIONS is defined, and test_md5.c passes a function
 * as the ClientData (void *) of Tcl_CreateCommand. */
#include <stdio.h>

typedef void *ClientData;
typedef int CmdProc(ClientData, int);

struct funcdef {
    int nArg;
    void *pUserData;
    double (*xFunc)(struct funcdef *, double);
    const char *zName;
};

/* Enough of ceil and floor for the values below, without libm. */
static double xCeil(double x) { long n = (long)x; return (double)(n < x ? n + 1 : n); }
static double xFloor(double x) { long n = (long)x; return (double)(n > x ? n - 1 : n); }

static double call_math(struct funcdef *p, double x)
{
    double (*f)(double) = (double (*)(double))p->pUserData;
    return f(x);
}

#define MFUNCTION(zName, nArg, xPtr, xFunc) {nArg, xPtr, xFunc, #zName}

/* Static data: the function's address in a void * member, no cast. */
static struct funcdef aFunc[] = {
    MFUNCTION(ceil, 1, xCeil, call_math),
    MFUNCTION(floor, 1, xFloor, call_math),
};

/* test_md5.c: a digest function travels as the command's ClientData. */
static void to_base16(unsigned char *digest, char *out) { sprintf(out, "%02x", digest[0]); }

static int md5_cmd(ClientData cd, int x)
{
    void (*converter)(unsigned char *, char *) = (void (*)(unsigned char *, char *))cd;
    unsigned char d[1] = {(unsigned char)x};
    char buf[3];
    converter(d, buf);
    return buf[0] == 'a' && buf[1] == 'b';
}

static ClientData registered;
static CmdProc *registered_proc;

static void create_command(CmdProc *proc, ClientData cd)
{
    registered_proc = proc;
    registered = cd;
}

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

int main(void)
{
    CHECK(aFunc[0].xFunc(&aFunc[0], 1.25) == 2.0);
    CHECK(aFunc[1].xFunc(&aFunc[1], 1.75) == 1.0);
    create_command(md5_cmd, to_base16);
    CHECK(registered_proc(registered, 0xab) == 1);

    /* Assignment and return in both directions, without casts. */
    void *p = xCeil;
    double (*back)(double) = p;
    CHECK(back(0.5) == 1.0);
    return failures != 0;
}
