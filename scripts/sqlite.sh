#!/bin/sh
# SQLite 3.54.1 with testfixture and testrunner (vault/CONTRACT.md, sections
# 5 and 6). Configures the pristine .cache/src/sqlite-src-3540100 out of the
# tree, in build/sqlite/, with CC=$CINCEL; builds testfixture and sqlite3
# there; and runs `./testfixture <tree>/test/testrunner.tcl veryquick` from
# build/sqlite/. Passes if the table jobs of build/sqlite/testrunner.db has
# at least one row in state `done` and none in a state other than `done` or
# `omit`.
#
# Options passed (section 5 allows configure and make options; LIMITATIONS.md
# says why): `make CFLAGS='-O2 -fpermissive'`. The sources of testfixture and
# sqlite3 contain C11 constraint and syntax violations that gcc only warns
# about, and cincel rejects them unless -fpermissive is given: a function
# converted to void * without a cast (func.c's MFUNCTION table, which the
# default configure enables with SQLITE_ENABLE_MATH_FUNCTIONS, and
# test_md5.c), struct dirent * from readdir64 (test_fs.c and fileio.c; glibc
# renames readdir with a macro for a compiler without __GNUC__), and a ';'
# alone at file scope (ext/misc/base64.c, base85.c and basexx.c). configure
# itself runs with cincel's defaults. The programs that the build runs on
# this machine (jimsh0, lemon, mkkeywordhash, mksourceid, src-verify) are
# compiled with the build compiler, `cc`, as configure chooses. The suite
# runs with `gcc` naming cincel (scripts/sqlite-gcc.sh): test/shellB.test
# builds the fossildelta extension with `gcc` by name.
#
# The tree is not modified: every generated file goes to build/sqlite/, and
# a path of the tree added or removed during the run, or a file newer than
# its start, fails the harness. The suite's own byproducts in the tree
# (test/probe.txt) are removed first; scripts/sqlite-tree.sh says why.
# Outputs: build/verify/sqlite-configure.log, sqlite-build.log and
# sqlite-tests.log; the runner's own testrunner.log and testrunner.db stay in
# build/sqlite/. testrunner.tcl reads NJOB from the environment as its
# number of jobs; its default is the number of cores.
# Exit: 0 pass, 1 fail, 77 missing tclsh, tclConfig.sh or another tool.
set -u
HARNESS=sqlite.sh
. "$(dirname -- "$0")/lib.sh"
need make tclsh python3 as ld

# The same places the checkers and autosetup's find_tclconfig.tcl look.
tclconfig=
for f in /usr/lib*/tclConfig.sh /usr/lib*/tcl8*/tclConfig.sh /usr/lib/x86_64-linux-gnu/tcl*/tclConfig.sh; do
    if [ -f "$f" ]; then
        tclconfig=$f
        break
    fi
done
if [ -z "$tclconfig" ]; then
    echo "$HARNESS: missing tclConfig.sh (install tcl)" >&2
    exit 77
fi

SRC="$ROOT/.cache/src/sqlite-src-3540100"
[ -f "$SRC/main.mk" ] && [ -f "$SRC/test/testrunner.tcl" ] || die "$SRC is missing (run make fetch)"

# A make above this one (make verify) must not pass its own variables, CC
# among them, down to SQLite's makefile.
unset MAKEFLAGS MFLAGS MAKELEVEL

work="$ROOT/build/sqlite"
rm -rf "$work" && mkdir -p "$work" || exit 1
stamp="$work/.harness-start"
tree_list="$work/.harness-tree"
sh "$ROOT/scripts/sqlite-tree.sh" snapshot "$SRC" "$tree_list" || exit 1
: > "$stamp" || exit 1

# configure is a four-line wrapper: it runs autosetup/autosetup with the
# tclsh that autosetup/autosetup-find-tclsh finds, with WRAPPER naming
# itself. An extraction that lost the archive's execute bits (make fetch
# before it kept them) cannot run it; the same command is then run here.
configure_log="$VERIFY/sqlite-configure.log"
if [ -x "$SRC/configure" ] && [ -x "$SRC/autosetup/autosetup-find-tclsh" ]; then
    (cd "$work" && "$SRC/configure" "CC=$CINCEL" "--with-tcl=$(dirname "$tclconfig")")
else
    (cd "$work" && WRAPPER="$SRC/configure" && export WRAPPER &&
        tclsh "$SRC/autosetup/autosetup" "CC=$CINCEL" "--with-tcl=$(dirname "$tclconfig")")
fi > "$configure_log" 2>&1
status=$?
cat "$configure_log"
[ "$status" -eq 0 ] || die "configure exited with $status"
[ -f "$work/Makefile" ] || die "configure wrote no Makefile"

jobs=$(getconf _NPROCESSORS_ONLN 2> /dev/null) || jobs=1
build_log="$VERIFY/sqlite-build.log"
(cd "$work" && make -j"$jobs" "CFLAGS=-O2 -fpermissive" testfixture sqlite3) > "$build_log" 2>&1
status=$?
tail -n 40 "$build_log"
[ "$status" -eq 0 ] || die "make testfixture sqlite3 exited with $status"
for bin in testfixture sqlite3; do
    [ -x "$work/$bin" ] || die "make built no $bin"
done

# test/shellB.test compiles ext/misc/fossildelta.c with `gcc` by name;
# scripts/sqlite-gcc.sh makes that name cincel for the suite only.
alias_dir="$work/.harness-bin"
sh "$ROOT/scripts/sqlite-gcc.sh" "$alias_dir" "$CINCEL" || exit 1
test_log="$VERIFY/sqlite-tests.log"
(cd "$work" && PATH="$alias_dir:$PATH" && export PATH &&
    ./testfixture "$SRC/test/testrunner.tcl" veryquick) > "$test_log" 2>&1
status=$?
tail -n 40 "$test_log"
echo "$HARNESS: testrunner.tcl exited with $status"

sh "$ROOT/scripts/sqlite-tree.sh" check "$SRC" "$tree_list" "$stamp" || exit 1

db="$work/testrunner.db"
[ -f "$db" ] || die "testrunner.tcl wrote no $db"
python3 -I - "$db" << 'PY'
import sqlite3, sys
con = sqlite3.connect("file:%s?mode=ro" % sys.argv[1], uri=True)
rows = con.execute("SELECT state, count(*) FROM jobs GROUP BY state ORDER BY state").fetchall()
for state, n in rows:
    print("SQLITE jobs state=%s count=%d" % (state, n))
counts = dict(rows)
bad = [s for s in counts if s not in ("done", "omit")]
for state, name in con.execute("SELECT state, displayname FROM jobs WHERE state NOT IN ('done', 'omit')"
                               " ORDER BY displayname LIMIT 50"):
    print("SQLITE %s %s" % (state, name))
sys.exit(1 if bad or counts.get("done", 0) == 0 else 0)
PY
status=$?
[ "$status" -eq 0 ] || die "testrunner.db has jobs in states other than done and omit, or none done"
echo "SQLITE ok"
exit 0
