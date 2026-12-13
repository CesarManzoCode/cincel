/* A struct defined again inside its own definition (C11 6.7.2.3p1). */
struct s { struct s { int a; } x; };
int main(void) { return 0; }
