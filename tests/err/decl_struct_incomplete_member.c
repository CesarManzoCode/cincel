/* A member of incomplete struct type (C11 6.7.2.1p3). */
struct t;
struct s { struct t m; };
int main(void) { return 0; }
