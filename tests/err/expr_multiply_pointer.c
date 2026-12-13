/* The operands of * must be arithmetic (C11 6.5.5p2). */
int main(void)
{
    int i = 0;
    int *p = &i;
    return (int)(long)(p * 2);
}
