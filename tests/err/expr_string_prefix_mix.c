/* Adjacent literals with different encoding prefixes cannot be concatenated (C11 6.4.5p2). */
int main(void)
{
    return sizeof(u"a" U"b");
}
