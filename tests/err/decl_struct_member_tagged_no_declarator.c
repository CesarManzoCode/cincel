/* A tagged struct without declarator is not an anonymous member
 * (C11 6.7.2.1p2, p13). */
struct t { int a; };
struct s { int b; struct t; };
int main(void) { return 0; }
