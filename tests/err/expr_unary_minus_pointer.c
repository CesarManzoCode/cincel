/* Unary - needs an arithmetic operand (C11 6.5.3.3p1). */
int main(void)
{
    int i = 0;
    int *p = -&i;
    return *p;
}
