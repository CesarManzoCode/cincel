/* Association types must not be variably modified (C11 6.5.1.1p2). */
int main(void)
{
    int n = 3;
    return _Generic(1, int[n]: 1, default: 2);
}
