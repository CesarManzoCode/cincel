/* A flexible array member that is not the last member (C11 6.7.2.1p3). */
struct s { int a[]; int n; };
int main(void) { return 0; }
