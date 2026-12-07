/* A string literal has array type and cannot be assigned (C11 6.5.16p2). */
int main(void)
{
    "abc" = 0;
    return 0;
}
