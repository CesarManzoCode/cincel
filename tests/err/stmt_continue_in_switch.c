/* A switch is not a loop for continue (C11 6.8.6.2p1). */
int main(void)
{
    switch (1) {
    case 1:
        continue;
    }
    return 0;
}
