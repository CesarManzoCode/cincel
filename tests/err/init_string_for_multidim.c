/* A string initializes an array of characters, not of arrays (C11 6.7.9p14). */
int main(void)
{
    char a[3][3] = "hello";
    return a[0][0];
}
