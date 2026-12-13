/* A designator list cannot go below a scalar (C11 6.7.9p7). */
struct s {
    int a;
};

int main(void)
{
    struct s v = {.a.b = 1};
    return v.a;
}
