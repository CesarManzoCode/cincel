/* The argument of __builtin_nan is a string literal. */
int main(void)
{
    const char *s = "";
    return __builtin_nan(s) != 0;
}
