/* The controlling expression of switch must be an integer (C11 6.8.4.2p1). */
int main(void)
{
    int i = 0;
    switch (&i) {
    default:
        return 1;
    }
}
