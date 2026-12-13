/* More arguments than parameters (C11 6.10.3p4). */
#define f(a) a
int x = f(1, 2);
int main(void) { return 0; }
