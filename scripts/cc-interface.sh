#!/bin/sh
# cc-like interface (vault/CONTRACT.md, sections 2.4 and 6): exercises -E,
# -S, -c, -o, -I, -D, -U and -std=c11 on the fixed files of
# tests/driver/iface/. Checks with `file` that -c gives an ELF 64-bit LSB
# relocatable x86-64 object, that `as` accepts the output of -S, and that -E
# leaves no directive other than line markers and #pragma.
# Exit: 0 pass, 1 fail, 77 missing system tool.
set -u
HARNESS=cc-interface.sh
. "$(dirname -- "$0")/lib.sh"
need as ld file

src="$ROOT/tests/driver/iface/iface.c"
inc="$ROOT/tests/driver/iface/include"
expected="$ROOT/tests/driver/iface/iface.expected"
work="$VERIFY/cc-interface"
rm -rf "$work" && mkdir -p "$work" || exit 1
cd "$work" || exit 1

set -- -std=c11 -I "$inc" -D 'GREETING="hola"' -DREMOVED -U REMOVED

# Without -I, -D or -U the fixed file must not compile.
"$CINCEL" -std=c11 -c "$src" -o noflags.o 2> noflags.err \
    && die "the fixed file compiled without -I, -D and -U"
[ -e noflags.o ] && die "a rejected compilation left noflags.o"

# -E
"$CINCEL" "$@" -E "$src" -o iface.i || die "-E exited with $?"
[ -s iface.i ] || die "-E wrote nothing"
grep -n '^[[:space:]]*#' iface.i \
    | grep -v -E '^[0-9]+:# [0-9]+ "[^"]*"( [1-4])*$' \
    | grep -v -E '^[0-9]+:[[:space:]]*#[[:space:]]*pragma([[:space:]]|$)' > directives.txt
[ -s directives.txt ] && die "-E left directives: $(head -3 directives.txt)"
grep -q '^# [0-9][0-9]* ".*iface\.c"' iface.i || die "-E has no line marker for iface.c"
grep -q '#[[:space:]]*pragma[[:space:]]*iface[[:space:]]*keep' iface.i || die "-E dropped the #pragma"
grep -q '"hola"' iface.i || die "-D GREETING was not expanded"
grep -q 'iface_twice(21)' iface.i || die "the header found by -I was not expanded"
"$CINCEL" "$@" -E "$src" > stdout.i || die "-E to standard output exited with $?"
cmp -s iface.i stdout.i || die "-E -o and -E to standard output differ"

# -S, accepted by as
"$CINCEL" "$@" -S "$src" -o iface.s || die "-S exited with $?"
[ -s iface.s ] || die "-S wrote nothing"
as --64 iface.s -o from_as.o || die "as rejected the output of -S"

# -c, checked by file
"$CINCEL" "$@" -c "$src" -o iface.o || die "-c exited with $?"
file iface.o > file.txt || die "file exited with $?"
grep -q 'ELF 64-bit LSB relocatable, x86-64' file.txt || die "file says: $(cat file.txt)"

# Default names without -o: x.s and x.o in the current directory.
"$CINCEL" "$@" -S "$src" || die "-S without -o exited with $?"
[ -f iface.s ] || die "-S without -o did not write iface.s"
rm -f iface.o
"$CINCEL" "$@" -c "$src" || die "-c without -o exited with $?"
[ -f iface.o ] || die "-c without -o did not write iface.o"

# -o for the executable, from source and from the object.
"$CINCEL" "$@" "$src" -o iface || die "linking exited with $?"
./iface > iface.out || die "./iface exited with $?"
cmp -s "$expected" iface.out || die "./iface printed '$(cat iface.out)'"
"$CINCEL" iface.o -o iface_obj || die "linking iface.o exited with $?"
./iface_obj > iface_obj.out || die "./iface_obj exited with $?"
cmp -s "$expected" iface_obj.out || die "./iface_obj printed '$(cat iface_obj.out)'"

echo "CC-INTERFACE ok"
exit 0
