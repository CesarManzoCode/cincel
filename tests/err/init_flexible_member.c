/* A flexible array member has no elements to initialize (C11 6.7.2.1p18, 6.7.9p2). */
struct s {
    int n;
    int data[];
};

static struct s v = {1, {2, 3}};

int main(void)
{
    return v.n;
}
