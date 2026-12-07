/* A cast to an array type is invalid (C11 6.5.4p2). */
int main(void)
{
    int a[2] = {0};
    (int[2])a;
    return 0;
}
