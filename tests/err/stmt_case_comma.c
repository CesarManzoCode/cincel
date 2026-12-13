/* A comma operator is not allowed in a constant expression (C11 6.6p3). */
int main(void)
{
    switch (2) {
    case (1, 2):
        return 1;
    }
    return 0;
}
