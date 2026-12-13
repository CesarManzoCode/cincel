/* The result of an overflow builtin cannot be const. */
int main(void)
{
    const int r = 0;
    return __builtin_mul_overflow(1, 2, &r);
}
