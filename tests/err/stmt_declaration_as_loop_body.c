/* The body of while is a statement, not a declaration (C11 6.8.5p1). */
int main(void)
{
    while (0)
        int x;
    return 0;
}
