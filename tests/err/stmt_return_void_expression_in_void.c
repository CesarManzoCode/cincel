/* Not even a void expression may be returned from a void function (C11 6.8.6.4p1). */
void g(void);

void f(void)
{
    return g();
}

int main(void)
{
    f();
    return 0;
}
