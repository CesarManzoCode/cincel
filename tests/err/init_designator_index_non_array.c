/* An index designator applies only to an array (C11 6.7.9p6). */
struct s {
    int a;
};

int main(void)
{
    struct s v = {[0] = 1};
    return v.a;
}
