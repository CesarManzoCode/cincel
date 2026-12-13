/* A member designator applies only to a structure or union (C11 6.7.9p7). */
int main(void)
{
    int a[2] = {.x = 1};
    return a[0];
}
