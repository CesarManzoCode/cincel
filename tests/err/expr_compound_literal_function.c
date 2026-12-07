/* A compound literal must have an object type (C11 6.5.2.5p1). */
int main(void)
{
    (int(void)){0};
    return 0;
}
