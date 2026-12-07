/* A struct with a flexible array member inside another struct
 * (C11 6.7.2.1p3). */
struct f { int n; int a[]; };
struct g { struct f x; int y; };
int main(void) { return 0; }
