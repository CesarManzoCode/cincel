/* A member access in a declarator (C11 6.7.6p1). */
struct pair { int a; int b; };
int main(void)
{
    struct pair x.a = 10;
    return 0;
}
