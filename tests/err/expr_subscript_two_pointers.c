/* Exactly one operand of [] is a pointer (C11 6.5.2.1p1). */
int main(void)
{
    int a[2] = {0};
    int *p = a;
    return a[p];
}
