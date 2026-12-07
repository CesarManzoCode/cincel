/* The controlling expression of while must be scalar (C11 6.8.5p2). */
void f(void);

int main(void)
{
    while (f())
        ;
    return 0;
}
