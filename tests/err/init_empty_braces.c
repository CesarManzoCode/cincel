/* C11 does not allow an empty initializer list (C11 6.7.9p1). */
int main(void)
{
    int a[2] = {};
    return a[0];
}
