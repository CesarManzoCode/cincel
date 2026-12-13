/* More initializers than array elements (C11 6.7.9p2). */
static int a[2] = {1, 2, 3};

int main(void)
{
    return a[0];
}
