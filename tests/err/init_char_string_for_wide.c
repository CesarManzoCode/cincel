/* A character string cannot initialize an array of wchar_t (C11 6.7.9p14-15). */
int main(void)
{
    __typeof__(L'a') a[4] = "abc";
    return a[0];
}
