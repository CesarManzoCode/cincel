/* An address does not fit an int constant (C11 6.6p7, p9). */
int g;
int x = (int)&g;

int main(void)
{
    return x;
}
