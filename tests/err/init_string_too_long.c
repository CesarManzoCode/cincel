/* The string's characters, without the null, must fit the array (C11 6.7.9p2, p14). */
int main(void)
{
    char a[3] = "abcd";
    return a[0];
}
