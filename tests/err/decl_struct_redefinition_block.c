/* A struct defined twice in one block (C11 6.7.2.3p1). */
int main(void)
{
    struct x { int x; };
    struct x { int y; };
    return 0;
}
