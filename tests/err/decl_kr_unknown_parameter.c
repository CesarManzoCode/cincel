/* A K&R declaration for a name not in the identifier list (C11 6.9.1p6). */
int f(a)
    int a;
    int b;
{
    return a;
}
int main(void) { return 0; }
