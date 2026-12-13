/* A cast needs a scalar operand (C11 6.5.4p2). */
struct s {
    int x;
};

int main(void)
{
    struct s v = {0};
    return (int)v;
}
