/* A storage class between struct and its tag (C11 6.7.2.1p1). */
struct s { int a; };
struct static s foo;
int main(void) { return 0; }
