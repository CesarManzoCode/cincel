/* The left pointee must have all the qualifiers of the right one (C11 6.5.16.1p1). */
int main(void)
{
    const int c = 0;
    int *p;
    p = &c;
    return *p;
}
