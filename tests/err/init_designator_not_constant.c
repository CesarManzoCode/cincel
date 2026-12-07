/* An index designator needs an integer constant expression (C11 6.7.9p6). */
int main(void)
{
    int i = 0;
    int a[2] = {[i] = 1};
    return a[0];
}
