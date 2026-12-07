/* The address of a bit-field cannot be taken (C11 6.5.3.2p1). */
struct s {
    int b : 3;
};

int main(void)
{
    struct s v = {0};
    int *p = &v.b;
    return *p;
}
