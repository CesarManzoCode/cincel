/* A structure with a const member is not a modifiable lvalue (C11 6.3.2.1p1). */
struct s {
    const int k;
    int v;
};

int main(void)
{
    struct s a = {1, 2}, b = {3, 4};
    a = b;
    return a.v;
}
