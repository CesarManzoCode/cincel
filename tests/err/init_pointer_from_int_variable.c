/* An int variable cannot initialize a pointer (C11 6.7.9p11, 6.5.16.1p1). */
int main(void)
{
    int x = 0;
    int *p = x;
    return p != 0;
}
