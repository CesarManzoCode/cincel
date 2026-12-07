/* An array of structs with a flexible array member (C11 6.7.2.1p3). */
struct f { int n; int a[]; };
struct f arr[2];
int main(void) { return 0; }
