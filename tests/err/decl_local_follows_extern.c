/* A declaration without linkage after extern in the same block (C11 6.7p3). */
int main(void)
{
    extern int a;
    int a;
    return 0;
}
