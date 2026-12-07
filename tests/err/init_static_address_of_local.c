/* The address of an automatic object is not an address constant (C11 6.6p9). */
int main(void)
{
    int local = 0;
    static int *p = &local;
    return *p;
}
