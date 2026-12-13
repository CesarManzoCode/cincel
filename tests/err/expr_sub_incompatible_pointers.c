/* Subtracted pointers must point to compatible types (C11 6.5.6p3). */
int main(void)
{
    int i = 0;
    long l = 0;
    return (int)(&i - &l);
}
