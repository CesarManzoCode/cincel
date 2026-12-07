/* A structure needs a braced list or a compatible structure value (C11 6.7.9p13). */
struct s {
    int a;
};

int main(void)
{
    struct s v = 1;
    return v.a;
}
