/* An index designator must lie inside the array (C11 6.7.9p6). */
int main(void)
{
    int a[2] = {[2] = 1};
    return a[0];
}
