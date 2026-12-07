/* extern in the declaration of a for statement (C11 6.8.5p3). */
int main(void)
{
    for (extern int i; ; )
        ;
    return 0;
}
