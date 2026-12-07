/* _Alignas on a register object (C11 6.7.5p2). */
int main(void)
{
    register _Alignas(16) int x;
    return 0;
}
