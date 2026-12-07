/* A wide string initializes only an array of wchar_t-compatible elements (C11 6.7.9p15). */
int main(void)
{
    char a[4] = L"abc";
    return a[0];
}
