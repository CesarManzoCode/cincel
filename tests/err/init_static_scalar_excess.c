/* A scalar takes a single initializer (C11 6.7.9p2, p11). */
static int x = {1, 2, 3};

int main(void)
{
    return x;
}
