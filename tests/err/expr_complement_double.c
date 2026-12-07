/* ~ needs an integer operand (C11 6.5.3.3p1). */
int main(void)
{
    double d = 1.0;
    return (int)~d;
}
