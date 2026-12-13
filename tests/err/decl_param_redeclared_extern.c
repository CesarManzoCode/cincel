/* A parameter redeclared with linkage in the body (C11 6.7p3). */
int f(int a)
{
    extern int a;
    return a;
}
int main(void) { return 0; }
