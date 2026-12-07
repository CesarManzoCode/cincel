/* A declaration right after a label: a label precedes a statement
 * (C11 6.8.1p1). */
int main(void)
{
l:
    int x = 0;
    return x;
}
