/* ! needs a scalar operand (C11 6.5.3.3p1). */
struct s {
    int x;
};

int main(void)
{
    struct s v = {0};
    return !v;
}
