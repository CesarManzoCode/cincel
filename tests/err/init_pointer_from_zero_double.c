/* 0.0 is not a null pointer constant (C11 6.3.2.3p3). */
int main(void)
{
    int *p = 0.0;
    return p != 0;
}
