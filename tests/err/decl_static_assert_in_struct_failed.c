/* A failed static assertion in a member list (C11 6.7.2.1p1). */
struct s {
    int a;
    _Static_assert(sizeof(int) == 2, "in struct");
};
int main(void) { return 0; }
