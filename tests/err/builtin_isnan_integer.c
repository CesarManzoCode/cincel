/* __builtin_isnan takes a floating operand. */
int main(void)
{
    int x = 1;
    return __builtin_isnan(x);
}
