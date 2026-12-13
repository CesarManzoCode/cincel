/* A static local needs a constant initializer (C11 6.7.9p4). */
int main(void)
{
    int a = 1;
    static int b = a * 2;
    return b;
}
