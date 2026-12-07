/* More initializers than array elements (C11 6.7.9p2). */
int main(void)
{
    int a[2] = {1, 2, 3};
    return a[0];
}
