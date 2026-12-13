/* ?: pointer operands must point to compatible types (C11 6.5.15p3). */
int main(void)
{
    int i = 0;
    long l = 0;
    return *(1 ? &i : &l) == 0;
}
