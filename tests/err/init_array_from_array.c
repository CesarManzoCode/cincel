/* An array cannot be initialized from another array (C11 6.7.9p16). */
int main(void)
{
    int b[2] = {1, 2};
    int a[2] = b;
    return a[0];
}
