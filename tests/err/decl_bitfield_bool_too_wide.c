/* A _Bool bit-field wider than 1 (C11 6.7.2.1p4). */
struct s { _Bool b : 2; };
int main(void) { return 0; }
