/* Long left-leaning chains below MAX_CHAIN_HEIGHT (parse.h) compile and
 * compute: 10000 additions, 2000 comma operands and 1000 member accesses
 * in a row. */
#define A1 x + x + x + x + x + x + x + x + x + x +
#define A2 A1 A1 A1 A1 A1 A1 A1 A1 A1 A1
#define A3 A2 A2 A2 A2 A2 A2 A2 A2 A2 A2
#define A4 A3 A3 A3 A3 A3 A3 A3 A3 A3 A3
#define C1 x, x, x, x, x, x, x, x, x, x,
#define C2 C1 C1 C1 C1 C1 C1 C1 C1 C1 C1
#define C3 C2 C2 C2 C2 C2 C2 C2 C2 C2 C2
#define S1 ->n->n->n->n->n->n->n->n->n->n
#define S2 S1 S1 S1 S1 S1 S1 S1 S1 S1 S1
#define S3 S2 S2 S2 S2 S2 S2 S2 S2 S2 S2

struct node { struct node *n; int v; };

static int sum(int x)
{
    return A4 0;
}

static int comma(int x)
{
    return (C3 C3 x + 1);
}

int main(void)
{
    struct node self = {&self, 7};
    if (sum(1) != 10000 || comma(4) != 5)
        return 1;
    if ((&self) S3 ->v != 7)
        return 2;
    return 0;
}
