/* goto must not jump into the scope of a variably modified typedef (C11 6.8.6.1p1). */
int main(void)
{
    int n = 3;
    goto inside;
    {
        typedef int row[n];
    inside:
        return (int)sizeof(row);
    }
}
