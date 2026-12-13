/* One operand of [] must be a pointer to an object type (C11 6.5.2.1p1). */
int main(void)
{
    int i = 0;
    return i[1];
}
