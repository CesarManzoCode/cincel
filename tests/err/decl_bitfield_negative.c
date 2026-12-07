/* A negative bit-field width (C11 6.7.2.1p4). */
struct s { int a : -1; };
int main(void) { return 0; }
