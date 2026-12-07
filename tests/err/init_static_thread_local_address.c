/* A thread-local object has no address constant (C11 6.6p9). */
_Thread_local int t;
int *p = &t;

int main(void)
{
    return *p;
}
