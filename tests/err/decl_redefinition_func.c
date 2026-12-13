/* Two definitions of one function (C11 6.9p5). */
int f(void) { return 0; }
int f(void) { return 1; }
int main(void) { return 0; }
