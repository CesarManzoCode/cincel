/* A braced string for a char array admits nothing after it (C11 6.7.9p2, p14). */
int main(void)
{
    char s[8] = {"ab", 'c'};
    return s[0];
}
