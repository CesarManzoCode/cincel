/* return converts as if by assignment: structures must be compatible (C11 6.8.6.4p3). */
struct one {
    int x;
};
struct two {
    int x;
};

struct one f(void)
{
    struct two v = {0};
    return v;
}

int main(void)
{
    return f().x;
}
