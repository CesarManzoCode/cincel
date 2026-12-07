/* A void function's return has no expression (C11 6.8.6.4p1). */
void f(void)
{
    return 1;
}

int main(void)
{
    f();
    return 0;
}
