/* Code generation end to end: the glibc's stdio.h, a variadic call to
 * printf (%al set), puts and the exit status of main. */
#include <stdio.h>

int main(void)
{
    printf("hola, mundo\n");
    printf("%d %s %c %ld\n", 42, "cincel", 'x', 1234567890123L);
    puts("adios");
    return 0;
}
