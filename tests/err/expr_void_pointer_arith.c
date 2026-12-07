/* Pointer arithmetic needs a pointer to a complete object type (C11 6.5.6p2). */
int main(void)
{
    char c = 0;
    void *p = &c;
    p = p + 1;
    return 0;
}
