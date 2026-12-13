/* C11 6.10.3.4, EXAMPLE: the result may be 2*f(9) or 2*9*g; cincel gives
 * 2*9*g, as gcc does. */
#define f(a) a*g
#define g(a) f(a)
f(2)(9)
