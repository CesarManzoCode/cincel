/* sizeof cannot be applied to a bit-field (C11 6.5.3.4p1). */
struct s {
    int b : 3;
};

int main(void)
{
    struct s v = {0};
    return (int)sizeof v.b;
}
