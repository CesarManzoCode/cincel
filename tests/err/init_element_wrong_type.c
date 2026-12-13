/* Each element converts as if by assignment (C11 6.7.9p11). */
int main(void)
{
    int *arr[3] = {0, 0, 1.0};
    return arr[0] != 0;
}
