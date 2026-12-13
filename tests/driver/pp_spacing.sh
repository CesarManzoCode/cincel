# -E never prints two tokens so that they would lex as different tokens.
set -u
. "$(dirname "$0")/pp/lib.sh"
run_E "$tmp/o.i" "$pp_dir/spacing.c"
has_line "$tmp/o.i" '+ +'
has_line "$tmp/o.i" '-+'
has_line "$tmp/o.i" 'a + +b'
has_line "$tmp/o.i" '. . .'
has_line "$tmp/o.i" 'x/ /y'
has_line "$tmp/o.i" '[a]'
has_line "$tmp/o.i" '1 .2'
has_line "$tmp/o.i" 'x+1'
exit 0
