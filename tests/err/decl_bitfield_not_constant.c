/* A bit-field width that is not a constant expression (C11 6.7.2.1p4). */
int w = 3;
struct s { int a : w; };
int main(void) { return 0; }
