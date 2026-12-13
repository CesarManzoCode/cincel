/* An initializer may not drop pointee qualifiers (C11 6.5.16.1p1). */
int main(void)
{
    const int c = 0;
    int *p = &c;
    return *p;
}
