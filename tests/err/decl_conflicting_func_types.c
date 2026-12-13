/* Conflicting types for a function (C11 6.7p4). */
int f(int);
int f(long);
int main(void) { return 0; }
