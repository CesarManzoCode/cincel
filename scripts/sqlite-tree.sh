#!/bin/sh
# Keeps the SQLite tree of scripts/sqlite.sh pristine (vault/CONTRACT.md,
# section 5) around a run of its test suite.
#
#   sqlite-tree.sh snapshot SRC LIST   before the run
#   sqlite-tree.sh check SRC LIST STAMP after the run
#
# The suite itself writes into the tree: test/shellB.test creates
# $testdir/probe.txt, and $testdir is the tree's test/ directory, because
# testrunner.tcl runs from the tree. Those files (BYPRODUCTS, none of them in
# the archive) are removed before the snapshot, which drops one left by an
# earlier run, and again after the run. snapshot writes the sorted list of
# every path under SRC to LIST; check fails if, after the removal, a path
# was added or removed since then, or a file other than a directory is
# newer than STAMP. Directories are only compared by name: removing a
# byproduct changes the time of its directory.
# Exit: 0 pristine, 1 not (or a usage error).
set -u
HARNESS=sqlite-tree.sh
BYPRODUCTS="test/probe.txt"

die() {
    echo "$HARNESS: FAIL: $*" >&2
    exit 1
}

remove_byproducts() {
    for f in $BYPRODUCTS; do
        rm -f "$1/$f" || die "cannot remove $1/$f"
    done
}

listing() {
    (cd "$1" && find . -print | LC_ALL=C sort)
}

[ $# -ge 3 ] || die "usage: $HARNESS snapshot SRC LIST | check SRC LIST STAMP"
cmd=$1 src=$2 list=$3
[ -d "$src" ] || die "$src is not a directory"
case $cmd in
snapshot)
    remove_byproducts "$src"
    listing "$src" > "$list" || die "cannot list $src"
    ;;
check)
    [ $# -eq 4 ] || die "usage: $HARNESS check SRC LIST STAMP"
    stamp=$4
    [ -f "$list" ] && [ -f "$stamp" ] || die "missing $list or $stamp"
    remove_byproducts "$src"
    paths=$(listing "$src" | LC_ALL=C comm -3 "$list" - | head -n 5)
    [ -z "$paths" ] || die "the source tree was modified (paths added or removed): $paths"
    changed=$(find "$src" ! -type d -newer "$stamp" -print | head -n 5)
    [ -z "$changed" ] || die "the source tree was modified: $changed"
    ;;
*)
    die "unknown command $cmd"
    ;;
esac
exit 0
