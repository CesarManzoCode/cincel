/* A nonzero integer cannot initialize a pointer (C11 6.5.16.1p1). */
static int *p = 10;

int main(void)
{
    return p != 0;
}
