/* Case ranges must not overlap other cases (C11 6.8.4.2p3). */
int main(void)
{
    switch (3) {
    case 1 ... 5:
        return 1;
    case 3:
        return 2;
    }
    return 0;
}
