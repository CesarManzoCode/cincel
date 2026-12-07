/* A cast needs a scalar or void target type (C11 6.5.4p2). */
struct s {
    int x;
};

int main(void)
{
    struct s v = (struct s)1;
    return v.x;
}
