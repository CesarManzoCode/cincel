/* An unsigned int bit-field narrower than int promotes to int in arithmetic,
 * shifts, unary operators and ?: (C11 6.3.1.1p2); stores still wrap to the
 * field width. */
struct s { unsigned a : 3; unsigned w : 32; unsigned v : 31; };
int main(void) {
    struct s x = {5, 1, 1};
    if (!(x.a - 8 < 0)) return 1;
    if (x.w - 2 < 0) return 2;
    if (!(x.v - 2 < 0)) return 3;
    if (!(-x.a < 0)) return 4;
    if (!((1 ? x.a : 0) - 9 < 0)) return 5;
    if (_Generic(x.a + 0, int: 0, default: 1)) return 6;
    if ((x.a >> 1) - 3 >= 0) return 7;
    x.a -= 6; if (x.a != 7) return 8;
    x.a++; if (x.a != 0) return 9;
    return 0;
}
