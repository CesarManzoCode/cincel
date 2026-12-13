/* The left operand of -> must be a pointer to a structure or union (C11 6.5.2.3p2). */
struct s {
    int x;
};

int main(void)
{
    struct s v = {0};
    return v->x;
}
