/* Two compatible types in one _Generic (C11 6.5.1.1p2). */
int n = _Generic(1, int: 1, signed int: 2);
int main(void) { return 0; }
