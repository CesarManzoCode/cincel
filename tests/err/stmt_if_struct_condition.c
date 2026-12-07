/* The controlling expression of if must be scalar (C11 6.8.4.1p1). */
struct s {
    int x;
};

int main(void)
{
    struct s v = {0};
    if (v)
        return 1;
    return 0;
}
