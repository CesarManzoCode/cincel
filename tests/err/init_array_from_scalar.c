/* An array needs a braced list or a string literal (C11 6.7.9p16). */
int main(void)
{
    int a[1] = 4;
    return a[0];
}
