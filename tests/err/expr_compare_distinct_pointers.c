/* Compared pointers must point to compatible types (C11 6.5.8p2, 6.5.9p2). */
int main(void)
{
    int i = 0;
    long l = 0;
    return &i == &l;
}
