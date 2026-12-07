/* The label of a goto must exist in the function (C11 6.8.6.1p1). */
int main(void)
{
    goto nowhere;
    return 0;
}
