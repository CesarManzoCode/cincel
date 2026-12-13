/* Assigned pointers must point to compatible types (C11 6.5.16.1p1). */
int main(void)
{
    long l = 0;
    int *p;
    p = &l;
    return *p;
}
