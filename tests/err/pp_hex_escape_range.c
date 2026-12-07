/* The value of \x100 does not fit in char (C11 6.4.4.4p9). */
int c = '\x100';
int main(void) { return 0; }
