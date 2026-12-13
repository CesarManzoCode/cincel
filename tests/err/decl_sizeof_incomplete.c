/* sizeof of an incomplete type (C11 6.5.3.4p1). */
struct s;
int n = sizeof(struct s);
int main(void) { return 0; }
