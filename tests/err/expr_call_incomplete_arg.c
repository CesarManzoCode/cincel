/* An argument of incomplete structure type cannot be passed (C11 6.5.2.2p4, 6.3.2.1p2). */
struct s;
extern struct s v;
void f();

int main(void)
{
    f(v);
    return 0;
}
