# --version prints `cincel 0.1.0` first; neither --version nor -v mention gcc
# or clang (vault/CONTRACT.md, section 2.4).
set -u
fail() { echo "version.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1

"$CINCEL" --version > out 2> err || fail "--version exited with $?"
first=$(sed -n 1p out)
[ "$first" = "cincel 0.1.0" ] || fail "first line is '$first'"
if grep -Eq 'gcc|clang' out err; then fail "--version mentions gcc or clang"; fi

"$CINCEL" -v > out 2> err || fail "-v without inputs exited with $?"
grep -q 'cincel 0.1.0' err || fail "-v does not print the version on stderr"
if grep -Eq 'gcc|clang' out err; then fail "-v mentions gcc or clang"; fi
exit 0
