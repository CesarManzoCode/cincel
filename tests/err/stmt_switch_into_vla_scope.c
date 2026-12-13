/* A switch must not jump into the scope of a VLA (C11 6.8.4.2p2). */
int main(void)
{
    int n = 3;
    switch (n) {
        int a[n];
    case 3:
        a[0] = 1;
        return a[0];
    }
    return 0;
}
