/* A struct that contains itself (C11 6.7.2.1p3). */
struct s { int x; struct s y; };
int main(void) { return 0; }
