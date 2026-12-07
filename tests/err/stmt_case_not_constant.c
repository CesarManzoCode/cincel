/* A case label needs an integer constant expression (C11 6.8.4.2p3). */
int main(void)
{
    int a = 1;
    switch (1) {
    case a:
        return 1;
    }
    return 0;
}
