/* A case label precedes a statement, not a declaration (C11 6.8.1p1). */
int main(void)
{
    switch (1) {
    case 1:
        int x = 1;
        return x;
    }
    return 0;
}
