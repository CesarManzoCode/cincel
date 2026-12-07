/* The second and third operands of ?: must have matching types (C11 6.5.15p3). */
struct s {
    int x;
};

int main(void)
{
    struct s v = {0};
    int i = 0;
    return (1 ? v : i).x;
}
