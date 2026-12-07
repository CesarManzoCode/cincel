/* _Alignas on a bit-field (C11 6.7.5p2). */
struct s { _Alignas(8) int a : 3; };
int main(void) { return 0; }
