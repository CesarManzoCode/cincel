/* Objects with static storage need constant initializers (C11 6.7.9p4). */
int a = 1;
int b = a + 1;

int main(void)
{
    return b;
}
