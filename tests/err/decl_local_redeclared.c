/* Two declarations without linkage in the same scope (C11 6.7p3). */
int main(void)
{
    int a;
    int a;
    return 0;
}
