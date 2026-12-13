/* # and ## with empty arguments (C11 6.10.3.2 and 6.10.3.3). */
#define str(x) #x
#define xstr(x) str(x)
#define cat(a, b) a ## b
#define cat3(a, b, c) a ## b ## c
#define EMPTY
#define f0() zero
1: str()
2: xstr(EMPTY)
3: [cat(,)]
4: [cat(x,)]
5: [cat(,y)]
6: [cat3(,,)]
7: [cat3(a,,c)]
8: str( )
9: [cat(EMPTY,)]
10: f0()
11: str(EMPTY)
12: [cat(, 1)2]
