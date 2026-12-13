/* A libc builtin has the libc prototype: memcpy takes three arguments. */
int main(void)
{
    char a[2], b[2];
    __builtin_memcpy(a, b);
    return 0;
}
