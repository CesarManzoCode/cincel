/* For -= with a pointer left operand the right one must be an integer (C11 6.5.16.2p1). */
int main(void)
{
    int a[2] = {0};
    int *p = a + 1, *q = a;
    p -= q;
    return 0;
}
