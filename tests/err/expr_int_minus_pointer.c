/* An integer minus a pointer is invalid (C11 6.5.6p3). */
int main(void)
{
    int a[2] = {0};
    int *p = a;
    return *(1 - p);
}
