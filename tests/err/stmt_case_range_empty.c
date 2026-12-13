/* A GNU case range must not be empty. */
int main(void)
{
    switch (1) {
    case 5 ... 1:
        return 1;
    }
    return 0;
}
