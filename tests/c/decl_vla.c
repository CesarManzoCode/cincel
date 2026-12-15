/* Variably modified types (C11 6.7.6.2): the size expression stays in the
 * type and is evaluated at run time. */

void use(void *p) { (void)p; }

void vla(int n)
{
    int a[n];
    typedef int row[n * 2];
    row r[2];
    int (*p)[n] = &a;
    static int (*sp)[3];
    use(a);
    use(r);
    use(p);
    use(sp);
    (void)sizeof a;
    (void)sizeof(row);
}

void vla_param(int n, int m, int a[n][m]);
void vla_proto(int, int [*]);
void vla_proto(int n, int a[n]);
void vla_star_2d(int n, int a[*][*]);

void vla_def(int n, int m, int a[n][m])
{
    int (*q)[m] = a;
    use(q);
}

int main(void)
{
    return 0;
}
