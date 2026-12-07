/* The controlling expression of switch must be an integer (C11 6.8.4.2p1). */
int main(void)
{
    double d = 1.0;
    switch (d) {
    default:
        return 1;
    }
}
