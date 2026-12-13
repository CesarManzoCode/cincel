/* sizeof of a type name needs parentheses (C11 6.5.3). */
int main(void)
{
    return (int)sizeof int;
}
