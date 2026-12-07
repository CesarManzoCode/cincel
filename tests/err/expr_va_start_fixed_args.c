/* va_start is only for functions with a variable argument list (C11 7.16.1.4). */
int f(int n)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, n);
    __builtin_va_end(ap);
    return n;
}

int main(void)
{
    return f(0);
}
