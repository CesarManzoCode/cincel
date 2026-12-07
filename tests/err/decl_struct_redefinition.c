/* A struct defined twice in one scope (C11 6.7.2.3p1). */
struct s { int a; };
struct s { int b; };
int main(void) { return 0; }
