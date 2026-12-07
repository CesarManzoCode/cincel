/* A block-scope extern declaration is not visible outside its block
 * (C11 6.2.1p4). */
int main(void)
{
    {
        extern int a;
    }
    return a;
}
int a = 1;
