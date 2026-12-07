/* *= needs arithmetic operands (C11 6.5.16.2p2, 6.5.5p2). */
int main(void)
{
    int i = 0;
    int *p = &i;
    p *= 2;
    return 0;
}
