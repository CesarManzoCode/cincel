/* A compound literal in a function has automatic storage (C11 6.5.2.5p5, 6.6p9). */
int main(void)
{
    static int *p = (int[]){1, 2};
    return p[0];
}
