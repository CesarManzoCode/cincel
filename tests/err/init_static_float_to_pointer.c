/* A floating constant cannot initialize a pointer (C11 6.5.16.1p1). */
static int *p = 1.0;

int main(void)
{
    return p != 0;
}
