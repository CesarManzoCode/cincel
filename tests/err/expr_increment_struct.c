/* ++ needs a real or pointer operand (C11 6.5.3.1p1). */
struct s {
    int x;
};

int main(void)
{
    struct s v = {0};
    v++;
    return 0;
}
