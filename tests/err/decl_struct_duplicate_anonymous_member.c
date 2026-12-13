/* A member name repeated through an anonymous struct (C11 6.7.2.1p13). */
struct s { int a; struct { int a; }; };
int main(void) { return 0; }
