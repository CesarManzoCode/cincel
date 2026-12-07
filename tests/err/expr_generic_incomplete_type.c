/* Association types must be complete object types (C11 6.5.1.1p2). */
struct s;

int main(void)
{
    return _Generic(1, struct s: 1, default: 2);
}
