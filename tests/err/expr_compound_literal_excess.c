/* A compound literal's initializer must fit its object (C11 6.5.2.5p2, 6.7.9p2). */
int main(void)
{
    int *p = (int[2]){1, 2, 3};
    return p[0];
}
