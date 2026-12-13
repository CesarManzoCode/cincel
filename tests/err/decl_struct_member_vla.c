/* A member of variably modified type (C11 6.7.6.2p2). */
int main(void)
{
    int n = 3;
    struct s { int a[n]; };
    return 0;
}
