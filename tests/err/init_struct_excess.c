/* More initializers than structure members (C11 6.7.9p2). */
struct s {
    int a, b;
};

int main(void)
{
    struct s v = {1, 2, 3};
    return v.a;
}
