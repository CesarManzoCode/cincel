/* A switch has at most one default label (C11 6.8.4.2p3). */
int main(void)
{
    switch (1) {
    default:
        return 1;
    default:
        return 2;
    }
}
