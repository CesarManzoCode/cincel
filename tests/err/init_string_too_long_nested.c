/* Each string must fit its subarray (C11 6.7.9p2, p14). */
static char a[2][3] = {"a", "bcde"};

int main(void)
{
    return a[0][0];
}
