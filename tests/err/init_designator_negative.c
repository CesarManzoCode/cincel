/* An index designator must not be negative (C11 6.7.9p6). */
int main(void)
{
    int a[] = {[-1] = 1};
    return a[0];
}
