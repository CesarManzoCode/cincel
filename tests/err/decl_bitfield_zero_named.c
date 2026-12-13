/* A named bit-field of width zero (C11 6.7.2.1p4). */
struct s { int a : 0; };
int main(void) { return 0; }
