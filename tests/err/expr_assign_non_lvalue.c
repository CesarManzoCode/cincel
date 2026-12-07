/* The left operand of = must be a modifiable lvalue (C11 6.5.16p2). */
int main(void)
{
    int a = 1;
    a + 3 = 4;
    return a;
}
