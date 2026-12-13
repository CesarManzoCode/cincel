/* A hexadecimal floating constant needs a binary exponent (C11 6.4.4.2p1). */
int main(void)
{
    double d = 0x1.8;
    return (int)d;
}
