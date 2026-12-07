/* A static variable length array (C11 6.7.6.2p2). */
void f(int n)
{
    static int a[n];
}
int main(void) { return 0; }
