/* Only an integer may be subtracted from a pointer (C11 6.5.6p3). */
int main(void)
{
    int a[2] = {0};
    int *p = a + 1;
    return *(p - 1.0);
}
