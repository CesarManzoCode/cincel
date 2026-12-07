/* A compound literal cannot have variable length array type (C11 6.5.2.5p1). */
int main(void)
{
    int n = 2;
    int *p = (int[n]){1, 2};
    return p[0];
}
