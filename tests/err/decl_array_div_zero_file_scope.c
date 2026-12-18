/* A size of 1/0 is not a constant expression (C11 6.6p4): at file scope
 * the array would be variably modified, which 6.7.6.2p2 forbids. */
int a[1 / 0];

int main(void)
{
    return 0;
}
