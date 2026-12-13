/* Tokens after #endif are a syntax error in C11. */
#ifdef X
#endif X
int main(void) { return 0; }
