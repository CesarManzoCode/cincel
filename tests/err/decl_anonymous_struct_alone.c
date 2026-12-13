/* A struct without tag and without declarator declares nothing (C11 6.7p2). */
struct { int a; };
int main(void) { return 0; }
