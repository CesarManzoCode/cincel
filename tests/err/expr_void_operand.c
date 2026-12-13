/* A void expression has no value (C11 6.3.2.2p1). */
void f(void);

int main(void)
{
    return f() + 1;
}
