/* _Static_assert without message is C2x, not C11 (C11 6.7.10p1). */
_Static_assert(1);
int main(void) { return 0; }
