/* A failed static assertion (C11 6.7.10p2). */
_Static_assert(sizeof(int) == 8, "int is not 8 bytes");
int main(void) { return 0; }
