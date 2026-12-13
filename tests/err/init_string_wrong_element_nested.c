/* A string for an inner array of unsigned int (C11 6.7.9p14). */
int main(void)
{
    unsigned int a[1][2] = {"a"};
    return (int)a[0][0];
}
