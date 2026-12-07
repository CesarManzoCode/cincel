/* A structure value must have a compatible type (C11 6.7.9p13). */
struct a {
    int x;
};
struct b {
    int x;
};

int main(void)
{
    struct b vb = {1};
    struct a va = vb;
    return va.x;
}
