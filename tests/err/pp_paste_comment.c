/* Pasting / and / does not make a comment. */
#define cat(a, b) a ## b
cat(/, /) int x;
int main(void) { return 0; }
