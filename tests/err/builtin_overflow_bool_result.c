/* The result of an overflow builtin cannot be a _Bool. */
int main(void)
{
    _Bool r;
    return __builtin_add_overflow(1, 2, &r);
}
