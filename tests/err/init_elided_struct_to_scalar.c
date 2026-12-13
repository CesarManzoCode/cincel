/* With braces elided, a structure value meets an int member (C11 6.7.9p11, p20). */
struct pair {
    int a, b;
};

int main(void)
{
    struct pair p = {1, 2};
    struct pair q = {1, p};
    return q.a;
}
