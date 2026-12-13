/* An expression statement may not use an incomplete structure value (C11 6.3.2.1p2). */
struct s;
extern struct s v;

int main(void)
{
    v;
    return 0;
}
