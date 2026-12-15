#!/bin/sh
# Determinism (vault/CONTRACT.md, sections 2.8 and 6). Compiles sqlite3.c of
# the SQLite amalgamation with -O2 -S and with -O2 -c in two different
# directories (different path lengths, time zones and locales) and requires
# identical sha256 sums of the .s and of the .o. The sums go to
# build/verify/determinism.sha256.
# Exit: 0 pass, 1 fail, 77 missing system tool.
set -u
HARNESS=determinism.sh
. "$(dirname -- "$0")/lib.sh"
need as sha256sum

AMAL="$ROOT/.cache/src/sqlite-amalgamation-3540100"
[ -f "$AMAL/sqlite3.c" ] || die "$AMAL is missing (run make fetch)"

work="$VERIFY/determinism"
rm -rf "$work" && mkdir -p "$work" || exit 1
sums="$VERIFY/determinism.sha256"
: > "$sums"

# compile DIR TZ LANG: copies the amalgamation to DIR and compiles it there.
compile() {
    dir=$1
    mkdir -p "$dir" || exit 1
    cp "$AMAL/sqlite3.c" "$AMAL/sqlite3.h" "$dir/" || exit 1
    (cd "$dir" && TZ=$2 LANG=$3 LC_ALL=$3 "$CINCEL" -O2 -S sqlite3.c -o sqlite3.s) \
        || die "cincel -O2 -S failed in $dir"
    (cd "$dir" && TZ=$2 LANG=$3 LC_ALL=$3 "$CINCEL" -O2 -c sqlite3.c -o sqlite3.o) \
        || die "cincel -O2 -c failed in $dir"
}

compile "$work/a" UTC C
compile "$work/second-directory-with-a-longer-name" Asia/Tokyo C.UTF-8

for f in sqlite3.s sqlite3.o; do
    a=$(cd "$work/a" && sha256sum "$f")
    b=$(cd "$work/second-directory-with-a-longer-name" && sha256sum "$f")
    printf '%s\n%s\n' "$a" "$b" >> "$sums"
    [ "$a" = "$b" ] || die "$f differs between directories: $a / $b"
done
cat "$sums"
echo "DETERMINISM ok"
exit 0
