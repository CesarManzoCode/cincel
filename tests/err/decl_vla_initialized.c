/* An initializer for a variable length array (C11 6.7.9p3). */
void f(int n)
{
    int a[n] = {0};
}
int main(void) { return 0; }
