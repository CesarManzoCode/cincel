/* A member designator must name a member (C11 6.7.9p7). */
struct s {
    int a;
};

int main(void)
{
    struct s v = {.b = 1};
    return v.a;
}
