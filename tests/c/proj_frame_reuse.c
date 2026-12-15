/* Spill slots shared by temporaries whose lives do not overlap: a function
 * with thousands of temporaries (the shape of an interpreter loop such as
 * Lua's luaV_execute, which its tests re-enter about 200 times through C)
 * recurses 1500 levels deep. With one 8-byte slot per temporary its frame
 * would be tens of KiB and the recursion would overflow an 8 MiB stack;
 * with shared slots it fits. The values must still be right: each level is
 * checked against the same steps done by a loop. Values that cross blocks
 * (a conditional expression, a loop) share nothing and stay right too. */
#include <stdio.h>

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

typedef unsigned long long u64;

/* One step: a handful of temporaries, all dead at the end of the statement. */
#define STEP(x, k) x = ((x * 31u + (x >> 3)) ^ (x << 5)) + (k) + (x % 7u) * (x & 0xffu);
#define STEP4(x, k) STEP(x, k) STEP(x, k + 1) STEP(x, k + 2) STEP(x, k + 3)
#define STEP16(x, k) STEP4(x, k) STEP4(x, k + 4) STEP4(x, k + 8) STEP4(x, k + 12)
#define STEP64(x, k) STEP16(x, k) STEP16(x, k + 16) STEP16(x, k + 32) STEP16(x, k + 48)
#define STEP256(x, k) STEP64(x, k) STEP64(x, k + 64) STEP64(x, k + 128) STEP64(x, k + 192)

static u64 one_step(u64 x, u64 k)
{
    STEP(x, k)
    return x;
}

static u64 steps_by_loop(u64 x)
{
    for (u64 k = 0; k < 512; k++)
        x = one_step(x, k);
    return x;
}

static int depth_reached;

static u64 heavy(u64 x, int depth)
{
    u64 start = x;
    STEP256(x, 0)
    STEP256(x, 256)
    if (steps_by_loop(start) != x)
        failures++;
    /* A value that crosses blocks. */
    u64 pick = (x & 1) ? x * 3 : x / 2;
    if (depth > depth_reached)
        depth_reached = depth;
    if (depth == 0)
        return pick;
    return heavy(x ^ pick, depth - 1) + 1;
}

int main(void)
{
    u64 r = heavy(12345, 1500);
    CHECK(depth_reached == 1500);
    /* The same chain computed without recursion. */
    u64 x = 12345, last = 0;
    for (int d = 1500; d >= 0; d--) {
        u64 y = steps_by_loop(x);
        u64 pick = (y & 1) ? y * 3 : y / 2;
        if (d == 0)
            last = pick;
        else
            x = y ^ pick;
    }
    CHECK(r == last + 1500);
    return failures != 0;
}
