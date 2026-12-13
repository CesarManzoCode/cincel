/* A union needs a braced list or a compatible union value (C11 6.7.9p13). */
union u {
    int a;
};

int main(void)
{
    union u v = 1;
    return v.a;
}
