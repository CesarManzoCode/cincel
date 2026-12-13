/* Compound assignment needs scalar operands (C11 6.5.16.2). */
struct s {
    int x;
};

int main(void)
{
    struct s v = {0};
    v += 1;
    return 0;
}
