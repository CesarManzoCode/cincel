#!/bin/sh
# Hello world (vault/CONTRACT.md, section 6): compiles
# `int main(void){puts("hola");}` with <stdio.h> as `cincel hola.c -o hola`,
# without -I, and compares its output with "hola".
# Exit: 0 pass, 1 fail, 77 missing system tool.
set -u
HARNESS=hello.sh
. "$(dirname -- "$0")/lib.sh"
need as ld

work="$VERIFY/hello"
rm -rf "$work" && mkdir -p "$work" || exit 1
cd "$work" || exit 1

cat > hola.c <<'SRC'
#include <stdio.h>
int main(void){puts("hola");}
SRC

"$CINCEL" hola.c -o hola || die "cincel exited with $?"
[ -x hola ] || die "no executable hola"
./hola > hola.out
status=$?
[ "$status" -eq 0 ] || die "./hola exited with $status"
printf 'hola\n' > hola.expected
cmp -s hola.expected hola.out || die "./hola printed '$(cat hola.out)'"
echo "HELLO ok"
exit 0
