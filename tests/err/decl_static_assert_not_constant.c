/* A static assertion that is not a constant expression (C11 6.7.10p1). */
int n = 1;
_Static_assert(n, "n");
int main(void) { return 0; }
