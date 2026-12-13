/* Addition needs at most one pointer operand (C11 6.5.6p2). */
int main(void)
{
    int a[2] = {0}, *p = a, *q = a;
    return *(p + q);
}
