# The installed glibc headers preprocess without errors and without
# __GNUC__, alone and together, with no -I (vault/CONTRACT.md, section 2.3).
set -u
. "$(dirname "$0")/pp/lib.sh"

headers="stdio.h stdlib.h string.h math.h stdint.h inttypes.h limits.h errno.h
signal.h setjmp.h time.h unistd.h pthread.h threads.h wchar.h"

check() {
    std=$1
    shift
    : > "$tmp/t.c"
    for h in "$@"; do printf '#include <%s>\n' "$h" >> "$tmp/t.c"; done
    printf '#ifdef __GNUC__\n#error __GNUC__ is defined\n#endif\n' >> "$tmp/t.c"
    "$CINCEL" -E $std "$tmp/t.c" > "$tmp/t.i" 2> "$tmp/err" ||
        fail "<$*> ${std:-default}: $(cat "$tmp/err")"
    # Only line markers and #pragma lines may start with '#'.
    if grep '^#' "$tmp/t.i" | grep -v '^# [0-9][0-9]* "' | grep -v '^#pragma ' | grep -q .; then
        fail "<$*> ${std:-default}: a directive is left in the output"
    fi
}

for std in "" -std=c11 -std=gnu11 -std=c99 -std=c17; do
    for h in $headers; do check "$std" "$h"; done
    check "$std" $headers
done
for h in $headers; do
    [ "$h" = threads.h ] && continue
    check -std=c89 "$h"
done
exit 0
