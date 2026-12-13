/* An enumerator value that is not a constant expression (C11 6.7.2.2p2). */
int v = 1;
enum e { A = v };
int main(void) { return 0; }
