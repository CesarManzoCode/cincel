/* A parameter redeclared in the outermost block of the body (C11 6.2.1p4,
 * 6.7p3). */
int f(int a)
{
    int a;
    return a;
}
int main(void) { return 0; }
