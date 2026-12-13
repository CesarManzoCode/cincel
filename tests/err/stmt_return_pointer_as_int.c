/* return converts as if by assignment: no pointer to int (C11 6.8.6.4p3). */
int f(void *p)
{
    return p;
}

int main(void)
{
    return f(0);
}
