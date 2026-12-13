/* ## must give a valid token (C11 6.10.3.3p3). */
#define cat(a, b) a ## b
int x = 1 cat(+, /) 2;
int main(void) { return 0; }
