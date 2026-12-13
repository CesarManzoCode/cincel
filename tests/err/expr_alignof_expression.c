/* _Alignof takes a parenthesized type name, not an expression (C11 6.5.3). */
int main(void)
{
    int x = 0;
    return (int)_Alignof(x);
}
