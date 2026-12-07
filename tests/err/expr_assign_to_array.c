/* An array is not a modifiable lvalue (C11 6.3.2.1p1, 6.5.16p2). */
int main(void)
{
    int a[2] = {0}, b[2] = {0};
    a = b;
    return a[0];
}
