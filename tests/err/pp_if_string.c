/* String literals are not allowed in #if. */
#if "a"
#endif
int main(void) { return 0; }
