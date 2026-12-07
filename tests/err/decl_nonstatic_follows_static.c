/* An object without storage class has external linkage, after a static
 * declaration (C11 6.2.2p5, p7). */
static int x;
int x;
int main(void) { return 0; }
