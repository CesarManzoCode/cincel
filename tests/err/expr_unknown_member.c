/* The member must be a member of the structure (C11 6.5.2.3p1). */
struct s {
    int x;
};

int main(void)
{
    struct s v = {0};
    return v.y;
}
