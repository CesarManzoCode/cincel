/* With _FILE_OFFSET_BITS 64 (which sqliteInt.h defines) and no __GNUC__,
 * glibc has no __REDIRECT: <dirent.h> renames readdir to readdir64 with a
 * macro, so `struct dirent *e = readdir(d)` assigns a struct dirent64 *
 * (incompatible pointer types: an error in C11, a warning with
 * -fpermissive). SQLite's test_fs.c and ext/misc/fileio.c do exactly that;
 * both structures have the same layout under _FILE_OFFSET_BITS 64, so the
 * program must still read the entries. */
#define _FILE_OFFSET_BITS 64
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static int failures;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #c);                     \
            failures++;                                                        \
        }                                                                      \
    } while (0)

int main(void)
{
    DIR *d = opendir(".");
    CHECK(d != NULL);
    if (!d)
        return 1;
    int dot = 0, dotdot = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0)
            dot = 1;
        if (strcmp(e->d_name, "..") == 0)
            dotdot = 1;
    }
    closedir(d);
    CHECK(dot && dotdot);

    /* stat is renamed as a whole (struct and function), so it agrees. */
    struct stat st;
    CHECK(stat(".", &st) == 0);
    CHECK(S_ISDIR(st.st_mode));
    CHECK(sizeof st.st_size == 8);
    return failures != 0;
}
