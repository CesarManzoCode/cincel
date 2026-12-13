/* _Thread_local at block scope without static or extern (C11 6.7.1p3). */
int main(void)
{
    _Thread_local int x;
    return 0;
}
