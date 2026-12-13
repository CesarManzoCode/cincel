# -E output: `# n "file"` markers, tokens on their source lines, #pragma
# and _Pragma kept, no other directive left.
set -u
. "$(dirname "$0")/pp/lib.sh"
cd "$pp_dir" || exit 1
run_E "$tmp/o.i" markers.c

head -n 1 "$tmp/o.i" | grep -Fxq '# 1 "markers.c"' || fail "first line: $(head -n 1 "$tmp/o.i")"
grep -Fxq '# 1 "dep2.h" 1' "$tmp/o.i" || fail "no marker entering dep2.h"
grep -Fxq '# 2 "markers.c" 2' "$tmp/o.i" || fail "no marker returning to markers.c"
grep -Fxq '#pragma cincel test pragma' "$tmp/o.i" || fail "#pragma not kept"
grep -Fxq '#pragma cincel from operator' "$tmp/o.i" || fail "_Pragma not turned into #pragma"
if grep '^#' "$tmp/o.i" | grep -v '^# [0-9][0-9]* "' | grep -v '^#pragma ' | grep -q .; then
    fail "a directive is left in the output"
fi
has_line "$tmp/o.i" 'file_is "markers.c" line_is 5'

# Presumed file and line of every word of the output.
awk '
/^# [0-9]+ "/ { line = $2 + 0; f = $3; gsub(/"/, "", f); next }
/^#pragma / { line++; next }
{ for (i = 1; i <= NF; i++) print $i, f, line; line++ }
' "$tmp/o.i" > "$tmp/where"
at() { grep -Fxq -- "$1 $2 $3" "$tmp/where" || fail "$1 is not at $2:$3: $(grep -- "^$1 " "$tmp/where")"; }
at 'dep2;' dep2.h 1
at first_line_token markers.c 2
at after_pragma markers.c 4
at file_is markers.c 5
at far_token markers.c 16
at renamed_token renamed.c 100
at m1 renamed.c 102
at m2 renamed.c 102
at next_token renamed.c 103
exit 0
