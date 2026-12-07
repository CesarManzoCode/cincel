/* A string literal is char *, incompatible with signed char * (C11 6.5.16.1p1). */
int main(void)
{
    signed char *p = "foo";
    return p[0];
}
