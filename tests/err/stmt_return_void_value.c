/* A void value cannot be returned from a non-void function (C11 6.8.6.4p3). */
void g(void);

int main(void)
{
    return g();
}
