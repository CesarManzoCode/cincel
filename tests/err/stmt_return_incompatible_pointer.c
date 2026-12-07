/* return converts as if by assignment (C11 6.8.6.4p3, 6.5.16.1p1). */
long *f(int *p)
{
    return p;
}

int main(void)
{
    return f(0) != 0;
}
