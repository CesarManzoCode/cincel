/* && needs scalar operands (C11 6.5.13p2). */
struct s {
    int x;
};

int main(void)
{
    struct s v = {0};
    return v && 1;
}
