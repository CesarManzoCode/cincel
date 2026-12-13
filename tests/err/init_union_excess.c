/* A union's braced list initializes one member only (C11 6.7.9p2, p17). */
union u {
    int i;
    double d;
};

int main(void)
{
    union u v = {1, 2.0};
    return v.i;
}
