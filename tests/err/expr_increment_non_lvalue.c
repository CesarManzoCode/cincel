/* The operand of ++ must be a modifiable lvalue (C11 6.5.3.1p1). */
int main(void)
{
    int a = 0;
    ++(a + 1);
    return a;
}
