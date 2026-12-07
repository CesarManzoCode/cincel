/* A variable is not a label (C11 6.8.6.1p1). */
int main(void)
{
    int a = 0;
    goto a;
    return a;
}
