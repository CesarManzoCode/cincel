/* typeof applied to a bit-field. */
struct s { int a : 3; } v;
__typeof__(v.a) x;
int main(void) { return 0; }
