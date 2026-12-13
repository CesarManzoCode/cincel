/* Nested initializers (C11 6.7.9p20-21): brace elision through arrays of
 * structures and multidimensional arrays, strings for arrays of char,
 * wchar_t, char16_t and char32_t (with and without room for the null
 * character), structures initialized by a structure value, implicit zeros,
 * and scalars in optional braces. */

int printf(const char *, ...);

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

struct pt {
    int x, y;
};

struct line {
    struct pt from, to;
    char label[4];
};

static int grid[2][3] = {1, 2, 3, 4};
static int grid2[2][3] = {{1}, {4, 5}};
static struct line lines[] = {1, 2, 3, 4, "ab", {{5}, {6, 7}, {'x'}}};
static char text[] = "hello";
static char exact[5] = "hello"; /* no room for the null: allowed */
static __typeof__(L'a') wide[] = L"wide";
static unsigned short u16[] = u"été";
static unsigned int u32[4] = U"\U0001F600";
static const char *names[] = {"zero", "one", 0};
static char matrix[2][4] = {"abc", {'d', 'e'}};
static int scalar = {42};

int main(void)
{
    CHECK(grid[0][0] == 1 && grid[0][2] == 3 && grid[1][0] == 4 && grid[1][1] == 0);
    CHECK(grid2[0][0] == 1 && grid2[0][1] == 0 && grid2[1][0] == 4 && grid2[1][1] == 5);

    CHECK(sizeof lines == 2 * sizeof(struct line));
    CHECK(lines[0].from.x == 1 && lines[0].from.y == 2 && lines[0].to.x == 3 &&
          lines[0].to.y == 4);
    CHECK(lines[0].label[0] == 'a' && lines[0].label[2] == 0);
    CHECK(lines[1].from.x == 5 && lines[1].from.y == 0 && lines[1].to.y == 7);
    CHECK(lines[1].label[0] == 'x' && lines[1].label[1] == 0);

    CHECK(sizeof text == 6 && text[4] == 'o' && text[5] == 0);
    CHECK(exact[4] == 'o');
    CHECK(sizeof wide == 5 * sizeof(int) && wide[0] == L'w' && wide[4] == 0);
    CHECK(sizeof u16 == 4 * 2 && u16[0] == 0xe9 && u16[1] == 't' && u16[3] == 0);
    CHECK(u32[0] == 0x1F600 && u32[1] == 0 && u32[3] == 0);
    CHECK(names[1][0] == 'o' && names[2] == 0);
    CHECK(matrix[0][2] == 'c' && matrix[0][3] == 0 && matrix[1][1] == 'e' && matrix[1][2] == 0);
    CHECK(scalar == 42);

    /* automatic objects */
    struct pt a = {1, 2};
    struct pt b = a; /* a structure value */
    struct line l = {a, b, "xy"};
    CHECK(l.from.y == 2 && l.to.x == 1 && l.label[1] == 'y' && l.label[3] == 0);
    struct line l2 = {.to = a, .from = {9}};
    CHECK(l2.from.x == 9 && l2.from.y == 0 && l2.to.y == 2 && l2.label[0] == 0);

    int n = 3;
    int arr[4] = {n, n * 2};
    CHECK(arr[0] == 3 && arr[1] == 6 && arr[2] == 0 && arr[3] == 0);
    char buf[10] = "ab";
    CHECK(buf[1] == 'b' && buf[2] == 0 && buf[9] == 0);
    double d[3][2] = {{1.5}, {2.5, 3.5}};
    CHECK(d[0][0] == 1.5 && d[0][1] == 0 && d[1][1] == 3.5 && d[2][0] == 0);
    long scalar_braced = {7};
    CHECK(scalar_braced == 7);
    return failures != 0;
}
