/* An exponent needs digits (C11 6.4.4.2p1). */
int main(void)
{
    double d = 1.0e;
    return (int)d;
}
