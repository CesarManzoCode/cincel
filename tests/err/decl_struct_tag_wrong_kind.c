/* A struct tag used as a union tag (C11 6.7.2.3p2). */
struct s { int a; };
union s *p;
int main(void) { return 0; }
