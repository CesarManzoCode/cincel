/* An inner braced list longer than its structure (C11 6.7.9p2). */
struct in {
    int a;
};
struct out {
    struct in i;
    int b;
};

int main(void)
{
    struct out v = {{1, 2}, 3};
    return v.b;
}
