/* The left operand of . must be a structure or union (C11 6.5.2.3p1). */
int main(void)
{
    int i = 0;
    return i.x;
}
