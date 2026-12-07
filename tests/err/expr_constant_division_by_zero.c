/* Division by zero in a constant expression (C11 6.6p4, 6.5.5p5). */
enum { BAD = 1 / 0 };

int main(void)
{
    return BAD;
}
