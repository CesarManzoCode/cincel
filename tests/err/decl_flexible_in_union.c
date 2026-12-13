/* A flexible array member in a union (C11 6.7.2.1p18). */
union u { int n; int a[]; };
int main(void) { return 0; }
