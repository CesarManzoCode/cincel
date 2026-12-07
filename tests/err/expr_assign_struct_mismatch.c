/* Assigned structures must have compatible types (C11 6.5.16.1p1). */
struct a {
    int x;
};
struct b {
    int x;
};

int main(void)
{
    struct a va = {0};
    struct b vb = {0};
    va = vb;
    return va.x;
}
