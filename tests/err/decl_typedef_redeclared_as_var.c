/* A typedef name redeclared as an object in the same scope (C11 6.7p3). */
typedef int T;
int T;
int main(void) { return 0; }
