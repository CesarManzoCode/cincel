/* restrict on a pointer to a function (C11 6.7.3p2). */
int (*restrict f)(void);
int main(void) { return 0; }
