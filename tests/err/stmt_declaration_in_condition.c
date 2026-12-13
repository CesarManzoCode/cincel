/* The condition of if is an expression (C11 6.8.4p1). */
int main(void)
{
    if (int x = 1)
        return x;
    return 0;
}
