/* A pointer takes a single initializer (C11 6.7.9p2, p11). */
int main(void)
{
    char *p = {'a', 'b'};
    return p != 0;
}
