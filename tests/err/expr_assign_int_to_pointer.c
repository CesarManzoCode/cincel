/* An integer other than a null pointer constant cannot be assigned to a pointer (C11 6.5.16.1p1). */
int main(void)
{
    int *p;
    int i = 4;
    p = i;
    return 0;
}
