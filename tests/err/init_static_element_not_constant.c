/* Every element of a static aggregate needs a constant (C11 6.7.9p4). */
int *p;
static int *arr[3] = {0, p, 0};

int main(void)
{
    return arr[0] != 0;
}
