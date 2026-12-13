/* A floating constant is not an integer constant expression (C11 6.6p6). */
int main(void)
{
    switch (1) {
    case 1.0:
        return 1;
    }
    return 0;
}
