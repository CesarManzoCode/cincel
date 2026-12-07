/* A parameter of incomplete type in a definition (C11 6.7.6.3p4). */
struct s;
int f(struct s x)
{
    return 0;
}
int main(void) { return 0; }
