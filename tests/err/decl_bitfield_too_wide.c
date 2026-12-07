/* A bit-field wider than its type (C11 6.7.2.1p4). */
struct s { int a : 33; };
int main(void) { return 0; }
