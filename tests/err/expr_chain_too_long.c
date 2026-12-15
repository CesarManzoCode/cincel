/* A chain of 100000 additions is longer than MAX_CHAIN_HEIGHT (parse.h):
 * an error, not a stack overflow in the passes that walk the tree. */
#define A1 x + x + x + x + x + x + x + x + x + x +
#define A2 A1 A1 A1 A1 A1 A1 A1 A1 A1 A1
#define A3 A2 A2 A2 A2 A2 A2 A2 A2 A2 A2
#define A4 A3 A3 A3 A3 A3 A3 A3 A3 A3 A3
#define A5 A4 A4 A4 A4 A4 A4 A4 A4 A4 A4
int f(int x)
{
    return A5 x;
}
