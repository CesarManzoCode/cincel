/* A struct whose only member is an unnamed bit-field (C11 6.7.2.1p8). */
struct s { int : 3; };
int main(void) { return 0; }
