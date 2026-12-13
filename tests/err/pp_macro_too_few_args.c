/* Fewer arguments than parameters (C11 6.10.3p4). */
#define f(a, b) a
int x = f(1);
int main(void) { return 0; }
