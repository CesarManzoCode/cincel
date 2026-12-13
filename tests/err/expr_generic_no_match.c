/* The controlling type must match an association when there is no default (C11 6.5.1.1p2). */
int main(void)
{
    return _Generic(1.0, int: 1, long: 2);
}
