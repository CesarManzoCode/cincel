/* Pointer arithmetic needs a pointer to an object type (C11 6.5.6p2). */
int main(void)
{
    int (*fp)(void) = main;
    fp = fp + 1;
    return 0;
}
