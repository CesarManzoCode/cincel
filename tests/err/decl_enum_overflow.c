/* The implicit value after INT_MAX does not fit in int (C11 6.7.2.2p2). */
enum e { A = 2147483647, B };
int main(void) { return 0; }
