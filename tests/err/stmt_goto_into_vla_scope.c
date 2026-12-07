/* goto must not jump into the scope of a VLA (C11 6.8.6.1p1). */
int main(void)
{
    int n = 3;
    goto inside;
    {
        int a[n];
    inside:
        a[0] = 1;
        return a[0];
    }
}
