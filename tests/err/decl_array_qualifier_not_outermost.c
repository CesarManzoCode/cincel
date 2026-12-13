/* Qualifiers in [] that is not the outermost derivation of a parameter
 * (C11 6.7.6.2p1). */
int f(int a[3][const 4]);
int main(void) { return 0; }
