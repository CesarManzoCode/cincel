/* The argument list never closes. */
#define f(a) a
int x = f(1,
int main(void) { return 0; }
