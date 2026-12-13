/* Member access needs a complete structure (C11 6.5.2.3p1). */
struct s;

int f(struct s *p)
{
    return p->x;
}

int main(void)
{
    return 0;
}
