/* A pointer compares only with a null pointer constant, not another integer (C11 6.5.9p2). */
int main(void)
{
    int i = 0;
    return &i == 5;
}
