/* A call must give as many arguments as the prototype has parameters (C11 6.5.2.2p2). */
int f(int a, int b);

int main(void)
{
    return f(1);
}
