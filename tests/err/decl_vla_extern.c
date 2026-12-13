/* A variably modified object with linkage (C11 6.7.6.2p2). */
void f(int n)
{
    extern int (*p)[n];
}
int main(void) { return 0; }
