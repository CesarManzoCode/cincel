/* __VA_ARGS__ (C11 6.10.3.1) and the GNU `, ## __VA_ARGS__`. */
#define debug(...) fprintf(stderr, __VA_ARGS__)
#define count(...) n(__VA_ARGS__)
#define first(x, ...) x
#define rest(x, ...) __VA_ARGS__
#define str(...) #__VA_ARGS__
#define gnu(fmt, ...) printf(fmt, ## __VA_ARGS__)
#define ONE 1
1: debug(a, b, c)
2: count()
3: first(1, 2, 3)
4: [rest(1)]
5: [rest(1, 2, (3, 4))]
6: str(a , b,c)
7: gnu("x")
8: gnu("x", 1, 2)
9: str()
10: rest(0, ONE, (ONE))
