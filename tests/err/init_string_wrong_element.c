/* A character string initializes only an array of character type (C11 6.7.9p14). */
int main(void)
{
    long a[4] = "abc";
    return (int)a[0];
}
