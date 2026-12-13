/* A prototype with float is not compatible with a declaration without
 * prototype (C11 6.7.6.3p15). */
int f();
int f(float);
int main(void) { return 0; }
