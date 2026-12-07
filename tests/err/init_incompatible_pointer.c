/* Initializers convert as if by assignment (C11 6.7.9p11, 6.5.16.1p1). */
int main(void)
{
    int arr[4] = {0};
    int (*p)[3] = &arr;
    return (*p)[0];
}
