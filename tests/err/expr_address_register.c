/* The address of a register object cannot be taken (C11 6.5.3.2p1). */
int main(void)
{
    register int r = 0;
    int *p = &r;
    return *p;
}
