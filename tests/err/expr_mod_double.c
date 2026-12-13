/* The operands of % must be integers (C11 6.5.5p2). */
int main(void)
{
    double d = 5.0;
    return (int)(d % 2);
}
