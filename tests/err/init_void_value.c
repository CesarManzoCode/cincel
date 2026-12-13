/* A void expression has no value to initialize with (C11 6.3.2.2p1). */
void f(void);

int main(void)
{
    int x = f();
    return x;
}
