/* The operands of << must be integers (C11 6.5.7p2). */
int main(void)
{
    double d = 1.0;
    return (int)(d << 1);
}
