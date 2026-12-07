/* 'x' and 120 are the same case value (C11 6.8.4.2p3). */
int main(void)
{
    switch (120) {
    case 'x':
        return 1;
    case 120:
        return 2;
    }
    return 0;
}
