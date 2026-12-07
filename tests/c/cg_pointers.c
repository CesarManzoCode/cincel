/* Pointers in generated code: arithmetic and differences scaled by the
 * element size, comparisons, pointers to pointers, to structure members,
 * a linked list on the heap, and copies of structures (block copies) by
 * assignment and through pointers. */
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

struct node {
    int value;
    struct node *next;
};

struct big {
    long a[9];
    char tag;
    short s;
};

static struct node *push(struct node *head, int v)
{
    struct node *n = malloc(sizeof *n);
    n->value = v;
    n->next = head;
    return n;
}

static void swap(int **a, int **b)
{
    int *t = *a;
    *a = *b;
    *b = t;
}

static void fill(struct big *b, long base)
{
    for (int i = 0; i < 9; i++)
        b->a[i] = base + i;
    b->tag = 't';
    b->s = -5;
}

static struct big global_big;

int main(void)
{
    long arr[10];
    for (int i = 0; i < 10; i++)
        arr[i] = i * i;
    long *p = arr, *q = &arr[7];
    CHECK(q - p == 7);
    CHECK(*(p + 3) == 9);
    CHECK(p[8] == 64);
    CHECK(*--q == 36);
    CHECK(*q++ == 36 && *q == 49);
    CHECK(p < q && q > p && p <= p && !(q <= p));
    CHECK((char *)q - (char *)p == 56);
    short sh[4] = {1, 2, 3, 4};
    short *ps = sh + 4;
    CHECK(ps - sh == 4);
    CHECK(ps[-1] == 4);

    int x = 1, y = 2;
    int *px = &x, *py = &y;
    swap(&px, &py);
    CHECK(*px == 2 && *py == 1);
    int **pp = &px;
    **pp = 20;
    CHECK(y == 20);

    struct node *head = NULL;
    for (int i = 1; i <= 5; i++)
        head = push(head, i);
    int sum = 0, count = 0;
    for (struct node *n = head; n; n = n->next) {
        sum += n->value;
        count++;
    }
    CHECK(sum == 15 && count == 5);
    CHECK(head->value == 5 && head->next->next->value == 3);
    while (head) {
        struct node *n = head->next;
        free(head);
        head = n;
    }

    struct big b1, b2;
    fill(&b1, 100);
    b2 = b1;
    CHECK(b2.a[0] == 100 && b2.a[8] == 108 && b2.tag == 't' && b2.s == -5);
    global_big = b2;
    CHECK(global_big.a[4] == 104);
    struct big *pb = &b1;
    b1.a[2] = 0;
    *pb = global_big;
    CHECK(b1.a[2] == 102);
    int *pm = &b1.a[0] == &pb->a[0] ? (int *)0 : &x;
    CHECK(pm == 0);
    struct big zero = {0};
    CHECK(zero.a[8] == 0 && zero.tag == 0);
    CHECK(sizeof(struct big) == 80);
    void *vp = &b1;
    CHECK((struct big *)vp == pb);
    CHECK(p != NULL && !(p == NULL));
    return failures != 0;
}
