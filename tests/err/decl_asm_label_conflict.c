/* Two different asm labels for one function (CONTRACT 2.1). */
int f(void) __asm__("one");
int f(void) __asm__("two");
int main(void) { return 0; }
