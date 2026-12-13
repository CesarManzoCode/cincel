/* Arguments are converted as if by assignment (C11 6.5.2.2p2). */
struct s {
    int x;
};

int f(int a);

int main(void)
{
    struct s v = {0};
    return f(v);
}
