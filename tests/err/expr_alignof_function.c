/* _Alignof cannot be applied to a function type (C11 6.5.3.4p1). */
int main(void)
{
    return (int)_Alignof(int(void));
}
