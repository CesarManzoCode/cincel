/* A pointer cannot be converted to a floating type (C11 6.5.4p4). */
int main(void)
{
    int i = 0;
    double d = (double)&i;
    return (int)d;
}
