/* Case values are compared after conversion to the promoted type (C11 6.8.4.2p3, p5). */
int main(void)
{
    int x = 0;
    switch (x) {
    case 0:
        return 1;
    case 0x100000000L:
        return 2;
    }
    return 0;
}
