/* a++ is not an lvalue, so a++-- is invalid (C11 6.5.2.4p1). */
int main(void)
{
    int a = 0;
    a++--;
    return a;
}
