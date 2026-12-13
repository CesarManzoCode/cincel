/* Pointer arithmetic needs a pointer to a complete object type (C11 6.5.6p2). */
struct s;

int main(void)
{
    struct s *p = 0;
    p++;
    return 0;
}
