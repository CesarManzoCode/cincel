/* The first operand of ?: must be scalar (C11 6.5.15p2). */
struct s {
    int x;
};

int main(void)
{
    struct s v = {0};
    return v ? 1 : 2;
}
