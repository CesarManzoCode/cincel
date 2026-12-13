# Preprocessor errors use `file:line:column: error:`, exit with 1 and leave
# no output file (vault/CONTRACT.md, section 2.5).
set -u
. "$(dirname "$0")/pp/lib.sh"
cd "$pp_dir" || exit 1

reject() {
    src=$1
    where=$2
    shift 2
    "$CINCEL" "$@" "$src" -o "$tmp/out" 2> "$tmp/err"
    code=$?
    [ "$code" -eq 1 ] || fail "$src $*: exited with $code, expected 1: $(cat "$tmp/err")"
    grep -Fq "$src:$where: error:" "$tmp/err" || fail "$src $*: expected $src:$where: error:, got: $(cat "$tmp/err")"
    [ -e "$tmp/out" ] && fail "$src $*: the output file was left behind"
    return 0
}

reject diag_include.c 2:3 -E
reject diag_include.c 2:3 -c
reject diag_splice.c 2:5 -c
reject diag_if.c 3:1 -E
grep -q 'unterminated' "$tmp/err" || fail "diag_if.c: $(cat "$tmp/err")"
exit 0
