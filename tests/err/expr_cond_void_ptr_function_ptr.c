/* ?: may pair void * only with a pointer to an object type (C11 6.5.15p3). */
int main(void)
{
    void *v = 0;
    int c = 1;
    (void)(c ? v : main);
    return 0;
}
