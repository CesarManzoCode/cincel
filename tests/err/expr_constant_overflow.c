/* A constant expression must evaluate within the range of its type (C11 6.6p4). */
enum { BIG = 2147483647 + 1 };

int main(void)
{
    return BIG;
}
