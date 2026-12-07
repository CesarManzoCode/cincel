/* ?: with one void operand needs both void (C11 6.5.15p3). */
void f(void);

int main(void)
{
    int i = 0;
    1 ? f() : i;
    return 0;
}
