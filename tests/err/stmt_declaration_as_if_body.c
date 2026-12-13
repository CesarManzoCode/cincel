/* The body of if is a statement, not a declaration (C11 6.8.4p1). */
int main(void)
{
    if (1)
        int x = 1;
    return 0;
}
