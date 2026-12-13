/* sizeof needs a complete object type (C11 6.5.3.4p1). */
void f(void);

int main(void)
{
    return (int)sizeof f();
}
