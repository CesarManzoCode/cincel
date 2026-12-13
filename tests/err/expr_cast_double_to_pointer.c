/* A floating value cannot be converted to a pointer (C11 6.5.4p4). */
int main(void)
{
    double d = 0.0;
    int *p = (int *)d;
    return p != 0;
}
