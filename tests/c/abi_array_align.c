/* An array variable of 16 bytes or more is aligned to 16, whatever its
 * element type (System V x86-64 ABI 3.1.2); a smaller one keeps the
 * alignment of its elements. */

static int aligned16(const void *p)
{
    return (unsigned long)p % 16 == 0;
}

static signed char flat_static[16] = "x";
unsigned char nested_global[3][4][2] = {{"a"}, {"b"}};
short shorts[8];

int main(void)
{
    char flat_auto[22];
    char nested_auto[10][3];
    static char local_static[17];
    char small[15];
    if (!aligned16(flat_static) || !aligned16(nested_global) || !aligned16(shorts))
        return 1;
    if (!aligned16(flat_auto) || !aligned16(nested_auto) || !aligned16(local_static))
        return 2;
    if (_Alignof(char[32]) != 1)
        return 3;
    small[0] = 0;
    return small[0];
}
