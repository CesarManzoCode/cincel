/* Unary * needs a pointer operand (C11 6.5.3.2p2). */
int main(void)
{
    int i = 0;
    return *i;
}
