# Three constraints of C11 that the glibc and readline headers break, and
# that cincel, as gcc, lets pass only inside a system header (-isystem or a
# directory of section 2.3): an enumerator that only fits unsigned int
# (EPOLLET = 1u << 31 in <sys/epoll.h>, then of type unsigned int), an array
# of size zero (f_handle[0] in <bits/fcntl-linux.h>) and a macro redefined
# differently (CHAR_MAX in <readline/chardefs.h> and <limits.h>). The same
# lines in a header of the program are still errors (vault/CONTRACT.md,
# section 2.5).
set -u
fail() { echo "system_header_relaxed.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1
mkdir sys user || exit 1

printf 'enum { HIGH_BIT = 1u << 31, NEXT };\n' > sys/enum.h
printf 'struct handle { unsigned n; unsigned char bytes[0]; };\n' > sys/zero.h
printf '#define LIMIT 127\n#define LIMIT 255\n' > sys/redef.h
cp sys/enum.h sys/zero.h sys/redef.h user/ || exit 1

cat > main.c <<'SRC'
#include <enum.h>
#include <zero.h>
#include <redef.h>
int main(void)
{
    if (HIGH_BIT != 0x80000000u || NEXT != 0x80000001u || HIGH_BIT < 0)
        return 1;
    if (!__builtin_types_compatible_p(__typeof__(HIGH_BIT), unsigned int))
        return 2;
    if (sizeof(struct handle) != 4)
        return 3;
    return LIMIT != 255 ? 4 : 0;
}
SRC
"$CINCEL" -isystem sys main.c -o p 2> err || fail "-isystem: rejected: $(cat err)"
./p || fail "-isystem: the program returned $?"

for h in enum zero redef; do
    printf '#include <%s.h>\nint main(void) { return 0; }\n' "$h" > "$h.c"
    rm -f p
    "$CINCEL" -I user "$h.c" -o p 2> err
    code=$?
    [ "$code" -eq 1 ] || fail "$h.h as a program header: exit $code, expected 1"
    grep -q 'error:' err || fail "$h.h as a program header: no error message"
    [ -e p ] && fail "$h.h as a program header left an output file"
done
exit 0
