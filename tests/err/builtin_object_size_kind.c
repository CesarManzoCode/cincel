/* The second argument of __builtin_object_size is 0, 1, 2 or 3. */
int main(void)
{
    char buf[4];
    return (int)__builtin_object_size(buf, 4);
}
