/* A scalar cannot be assigned to a structure (C11 6.5.16.1p1). */
struct s {
    int x;
};

int main(void)
{
    struct s v;
    v = 1;
    return 0;
}
