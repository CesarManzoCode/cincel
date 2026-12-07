/* An lvalue of incomplete structure type has no value (C11 6.3.2.1p2). */
struct s;

int main(void)
{
    struct s *p = 0;
    *p;
    return 0;
}
