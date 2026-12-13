/* Relational operators need two pointers or two real values (C11 6.5.8p2). */
int main(void)
{
    int i = 0;
    return &i > 0;
}
