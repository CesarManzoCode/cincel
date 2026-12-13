/* Unary & needs an lvalue or function designator (C11 6.5.3.2p1). */
int main(void)
{
    int a = 0;
    int *p = &(a + 1);
    return *p;
}
