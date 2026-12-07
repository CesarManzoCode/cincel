/* The inner #ifdef closes, the outer one does not. */
#ifdef __STDC__
#ifdef X
#endif
int main(void) { return 0; }
