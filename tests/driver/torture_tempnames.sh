# The reasons of scripts/torture.py do not depend on the run
# (vault/CONTRACT.md, section 6, scripts/stage-equiv.sh): the names of
# cincel's temporary directory and of the script's work directories, which
# change on every run, are written as XXXXXX, and other text is kept.
set -u
fail() { echo "torture_tempnames.sh: $*" >&2; exit 1; }
: "${TESTS_DIR:?TESTS_DIR must name the tests directory}"
scripts="$TESTS_DIR/../scripts"
[ -f "$scripts/torture.py" ] || fail "scripts/torture.py is missing"

out=$(python3 - "$scripts" << 'PY'
import sys
sys.path.insert(0, sys.argv[1])
import torture
for err in (
    "\n/usr/bin/ld: /tmp/cincel-OwJpTc/1-20001121-1.o: in function `main':\nmore",
    "/usr/bin/ld: /tmp/cincel-SfuYBQ/1-20001121-1.o: in function `main':",
    "/usr/bin/ld: /tmp/cincel-torture-a_b1c2d3/tmpk3j4h5x_/t.o: undefined",
    "p.c:3:7: error: incompatible pointer types ('int *' from 'long *')",
):
    print(torture.first_line(err))
PY
) || fail "torture.py could not be imported"

expected="/usr/bin/ld: /tmp/cincel-XXXXXX/1-20001121-1.o: in function \`main':
/usr/bin/ld: /tmp/cincel-XXXXXX/1-20001121-1.o: in function \`main':
/usr/bin/ld: /tmp/cincel-torture-XXXXXX/tmpXXXXXX/t.o: undefined
p.c:3:7: error: incompatible pointer types ('int *' from 'long *')"
[ "$out" = "$expected" ] || fail "unexpected reasons:
$out"
exit 0
