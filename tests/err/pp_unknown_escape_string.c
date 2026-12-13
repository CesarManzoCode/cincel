/* \q is not an escape sequence (C11 6.4.4.4). */
const char *s = "\q";
int main(void) { return 0; }
