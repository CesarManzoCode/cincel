/* A type qualifier in the [] of a member is not a parameter (C11 6.7.6.2p1). */
struct s { int a[const 3]; };
int main(void) { return 0; }
