/* A function declared in the clause of a for statement (C11 6.8.5p3). */
int main(void)
{
    for (int f(void); ; )
        ;
    return 0;
}
