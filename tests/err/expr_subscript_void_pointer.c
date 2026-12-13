/* [] needs a pointer to a complete object type (C11 6.5.2.1p1). */
int main(void)
{
    char c = 0;
    void *p = &c;
    p[0];
    return 0;
}
