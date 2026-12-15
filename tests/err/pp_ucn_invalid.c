/* \u0041 is not a valid universal character name (C11 6.4.3p2). */
const char *s = "\u0041";
int main(void) { return 0; }
