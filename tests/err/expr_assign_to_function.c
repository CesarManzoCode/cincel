/* A function designator is not an lvalue (C11 6.3.2.1p1, 6.5.16p2). */
int f(void);

int main(void)
{
    f = 0;
    return 0;
}
