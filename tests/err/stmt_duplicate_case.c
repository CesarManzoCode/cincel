/* Two case constants of a switch must differ (C11 6.8.4.2p3). */
int main(void)
{
    switch (2) {
    case 1:
    case 2:
    case 1:
        return 1;
    }
    return 0;
}
