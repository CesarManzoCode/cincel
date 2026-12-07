/* A generic selection has at most one default association (C11 6.5.1.1p2). */
int main(void)
{
    return _Generic(1, default: 1, int: 2, default: 3);
}
