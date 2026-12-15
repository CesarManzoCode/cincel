# The SQLite 3.54.1 amalgamation compiled by cincel: a minimal program opens
# an in-memory database, creates and fills a table, runs one query and
# compares the row it prints. The amalgamation comes from .cache/src (make
# fetch); without it (as in CI, which does not fetch) the test says so on
# its standard error and passes, since there is nothing to compile.
set -u
fail() { echo "sqlite_amalgamation.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
tests=${TESTS_DIR:-$(cd "$(dirname "$0")/.." && pwd)}
amal="$tests/../.cache/src/sqlite-amalgamation-3540100"
if [ ! -f "$amal/sqlite3.c" ]; then
    echo "sqlite_amalgamation.sh: $amal is missing (make fetch); nothing to compile" >&2
    exit 0
fi
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1

cat > main.c <<'SRC'
#include <stdio.h>
#include <string.h>
#include "sqlite3.h"

static int print_row(void *ctx, int n, char **values, char **names)
{
    (void)ctx;
    (void)names;
    for (int i = 0; i < n; i++)
        printf("%s%s", i ? "|" : "", values[i] ? values[i] : "NULL");
    putchar('\n');
    return 0;
}

static int run(sqlite3 *db, const char *sql)
{
    char *err = NULL;
    if (sqlite3_exec(db, sql, print_row, NULL, &err) != SQLITE_OK) {
        fprintf(stderr, "%s: %s\n", sql, err ? err : "error");
        sqlite3_free(err);
        return 1;
    }
    return 0;
}

int main(void)
{
    sqlite3 *db;
    if (sqlite3_open(":memory:", &db) != SQLITE_OK)
        return 1;
    int bad = run(db, "CREATE TABLE t(a INTEGER PRIMARY KEY, b TEXT, c REAL);"
                      "INSERT INTO t(b, c) VALUES('uno', 1.5), ('dos', 2.25), ('tres', -0.75);");
    bad |= run(db, "SELECT count(*), sum(a), group_concat(b, '-' ORDER BY a DESC),"
                   " printf('%.3f', total(c)), upper(substr('cincel', 1, 3)),"
                   " length(hex(randomblob(8))), typeof(1 / 2.0)"
                   " FROM t WHERE a > 0;");
    bad |= sqlite3_close(db) != SQLITE_OK;
    return bad;
}
SRC

defs="-DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION"
"$CINCEL" -O1 $defs -c "$amal/sqlite3.c" -o sqlite3.o 2> err ||
    fail "compiling sqlite3.c failed: $(tail -n 5 err)"
"$CINCEL" -O1 -I"$amal" -c main.c -o main.o 2> err || fail "compiling main.c failed: $(cat err)"
"$CINCEL" main.o sqlite3.o -lm -o prog 2> err || fail "linking failed: $(cat err)"
./prog > out 2> err || fail "the program exited with $?: $(cat err)"
printf '%s\n' '3|6|tres-dos-uno|3.000|CIN|16|real' > want
cmp -s out want || fail "expected $(cat want), got $(cat out)"
exit 0
