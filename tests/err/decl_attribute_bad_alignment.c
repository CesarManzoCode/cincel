/* An aligned attribute that is not a power of two (CONTRACT 2.1). */
int x __attribute__((aligned(3)));
int main(void) { return 0; }
