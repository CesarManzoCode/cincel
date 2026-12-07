/* An array of incomplete type even behind a pointer (C11 6.7.6.2p1). */
struct incomplete;
struct s { struct incomplete (*array_pointer)[3]; };
int main(void) { return 0; }
