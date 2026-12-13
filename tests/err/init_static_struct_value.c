/* A structure value is not a constant expression (C11 6.7.9p4, 6.6p7). */
struct pair {
    int a, b;
};

int main(void)
{
    struct pair x = {1, 2};
    static struct pair y = x;
    return y.a;
}
