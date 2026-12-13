/* For += the right operand of an arithmetic left operand must be arithmetic (C11 6.5.16.2p1). */
int main(void)
{
    int a = 0, b = 0;
    int *p = &b;
    a += p;
    return a;
}
