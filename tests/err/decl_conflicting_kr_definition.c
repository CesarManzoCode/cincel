/* A K&R definition whose promoted parameter differs from the prototype
 * (C11 6.7.6.3p15). */
int f(char);
int f(c)
    char c;
{
    return c;
}
int main(void) { return 0; }
