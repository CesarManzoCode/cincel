/* Labels have function scope (C11 6.2.1p3). */
void f(void)
{
there:
    return;
}

int main(void)
{
    goto there;
}
