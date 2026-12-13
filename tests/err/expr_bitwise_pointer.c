/* The operands of & must be integers (C11 6.5.10p2). */
int main(void)
{
    int i = 0;
    return (int)(&i & 1);
}
