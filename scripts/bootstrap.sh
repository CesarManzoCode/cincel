#!/bin/sh
# Self-compilation and diverse double compilation (vault/CONTRACT.md,
# sections 2.8 and 6, decision D01).
#
#   sh scripts/bootstrap.sh gcc|clang|tcc
#       stage 1 = make CC=<root>     BUILDDIR=build/boot-<root>/s1
#       stage 2 = make CC=<stage 1>  BUILDDIR=build/boot-<root>/s2
#       stage 3 = make CC=<stage 2>  BUILDDIR=build/boot-<root>/s3
#       and requires `cmp s2/cincel s3/cincel` (fixed point).
#   sh scripts/bootstrap.sh
#       does the three roots and also requires the three stages 2 to be
#       identical (diverse double compilation).
#
# Every stage is built from scratch. The make output of each stage goes to
# build/verify/bootstrap/<root>-<stage>.log and the sha256 of every binary
# to build/verify/bootstrap.sha256. CINCEL is not used: the harness builds
# its own compilers.
# Exit: 0 pass, 1 fail, 77 missing root compiler or system tool.
set -u
HARNESS=bootstrap.sh
OWN_CINCEL=1
. "$(dirname -- "$0")/lib.sh"

case $# in
0) roots="gcc clang tcc" ;;
1)
    case $1 in
    gcc | clang | tcc) roots=$1 ;;
    *) echo "usage: $0 [gcc|clang|tcc]" >&2; exit 2 ;;
    esac
    ;;
*) echo "usage: $0 [gcc|clang|tcc]" >&2; exit 2 ;;
esac
# shellcheck disable=SC2086
need make cmp sha256sum as ld $roots

# Under make verify, the variables of the outer make (CC, BUILDDIR,
# EXTRA_CFLAGS) must not reach the stage builds.
unset MAKEFLAGS MFLAGS MAKELEVEL EXTRA_CFLAGS EXTRA_LDFLAGS
jobs=$(nproc 2> /dev/null || echo 1)
logs="$VERIFY/bootstrap"
sums="$VERIFY/bootstrap.sha256"
rm -rf "$logs" && mkdir -p "$logs" || exit 1
: > "$sums"
cd "$ROOT" || exit 1

# stage ROOT N CC: builds build/boot-ROOT/sN/cincel with CC from scratch.
stage() {
    dir="build/boot-$1/s$2"
    rm -rf "$dir"
    make -j"$jobs" CC="$3" BUILDDIR="$dir" > "$logs/$1-s$2.log" 2>&1 \
        || die "stage $2 of $1 failed (see build/verify/bootstrap/$1-s$2.log)"
    [ -x "$dir/cincel" ] || die "stage $2 of $1 produced no $dir/cincel"
    sha256sum "$dir/cincel" >> "$sums"
}

for root in $roots; do
    stage "$root" 1 "$root"
    stage "$root" 2 "$ROOT/build/boot-$root/s1/cincel"
    stage "$root" 3 "$ROOT/build/boot-$root/s2/cincel"
    cmp "build/boot-$root/s2/cincel" "build/boot-$root/s3/cincel" \
        || die "no fixed point from $root: stage 2 and stage 3 differ"
    echo "BOOTSTRAP root=$root fixpoint=ok"
done

if [ $# -eq 0 ]; then
    for root in clang tcc; do
        cmp build/boot-gcc/s2/cincel "build/boot-$root/s2/cincel" \
            || die "diverse double compilation: stage 2 from gcc and from $root differ"
    done
    echo "BOOTSTRAP ddc=ok"
fi
cat "$sums"
exit 0
