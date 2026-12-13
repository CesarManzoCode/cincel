/* The called expression must be a pointer to function (C11 6.5.2.2p1). */
int main(void)
{
    int x = 0;
    return x();
}
