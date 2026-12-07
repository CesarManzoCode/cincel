/* A pointer cannot be assigned to an integer (C11 6.5.16.1p1). */
int main(void)
{
    int i = 0;
    long l;
    l = &i;
    return 0;
}
