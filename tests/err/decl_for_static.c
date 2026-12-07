/* static in the declaration of a for statement (C11 6.8.5p3). */
int main(void)
{
    for (static int i = 0; i < 3; i++)
        ;
    return 0;
}
