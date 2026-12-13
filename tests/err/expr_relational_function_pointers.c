/* Relational operators need pointers to object types (C11 6.5.8p2). */
int f(void);

int main(void)
{
    return f < main;
}
