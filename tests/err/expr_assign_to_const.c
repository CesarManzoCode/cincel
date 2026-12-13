/* A const-qualified object is not modifiable (C11 6.5.16p2). */
int main(void)
{
    const int x = 1;
    x = 2;
    return x;
}
