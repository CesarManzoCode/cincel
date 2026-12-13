/* extern after a declaration without linkage in the same block (C11 6.7p3). */
int main(void)
{
    int a;
    extern int a;
    return 0;
}
