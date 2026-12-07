/* A shift count at least the width of the type is not a constant (C11 6.6p4, 6.5.7p3). */
enum { BAD = 1 << 40 };

int main(void)
{
    return BAD;
}
