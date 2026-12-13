/* A scalar's initializer has no designators (C11 6.7.9p7). */
int main(void)
{
    int x = {[0] = 1};
    return x;
}
