/* A typedef name is not an expression (C11 6.5.1). */
typedef int T;

int main(void)
{
    return T;
}
