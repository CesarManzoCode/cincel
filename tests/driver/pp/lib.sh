# Helpers shared by the preprocessor tests tests/driver/pp_*.sh; they source
# this file, it is not a test by itself.
: "${CINCEL:?CINCEL must name the compiler under test}"
pp_dir=$(cd "$(dirname "$0")/pp" && pwd) || exit 1
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
test_name=$(basename "$0")

fail() { echo "$test_name: $*" >&2; exit 1; }

# Token spellings of -E output: line markers dropped, then every blank
# removed, so only the token sequence C11 specifies is compared.
squash() { grep -v '^# [0-9][0-9]* "' "$1" | tr -d ' \t\n'; }

# Text lines of -E output, without markers and blank lines.
text_lines() { grep -v '^# [0-9][0-9]* "' "$1" | grep -v '^[[:space:]]*$'; }

# run_E OUT ARGS...: cincel -E ARGS > OUT; any error fails the test.
run_E() {
    out=$1
    shift
    "$CINCEL" -E "$@" > "$out" 2> "$tmp/stderr" ||
        fail "cincel -E $* failed: $(cat "$tmp/stderr")"
}

# compare_tokens SOURCE EXPECTED ARGS...: tokens of `cincel -E ARGS SOURCE`
# against the file EXPECTED (both under pp/), ignoring white space.
compare_tokens() {
    src=$1
    want=$2
    shift 2
    run_E "$tmp/out.i" "$@" "$pp_dir/$src"
    squash "$tmp/out.i" > "$tmp/got"
    squash "$pp_dir/$want" > "$tmp/want"
    cmp -s "$tmp/got" "$tmp/want" ||
        fail "$src: tokens differ from $want; the output was:
$(text_lines "$tmp/out.i")"
}

# check_tokens NAME ARGS...: pp/NAME.c against pp/NAME.expected.
check_tokens() {
    n=$1
    shift
    compare_tokens "$n.c" "$n.expected" "$@"
}

# has_line FILE TEXT: the -E output in FILE has exactly this text line.
has_line() {
    text_lines "$1" | grep -Fxq -- "$2" || fail "no line '$2' in:
$(text_lines "$1")"
}

# lacks FILE TEXT: no line of FILE contains TEXT.
lacks() {
    if grep -Fq -- "$2" "$1"; then
        fail "unexpected '$2' in:
$(cat "$1")"
    fi
}
