/* _Thread_local with auto (C11 6.7.1p2). */
int main(void)
{
    auto _Thread_local int x;
    return 0;
}
