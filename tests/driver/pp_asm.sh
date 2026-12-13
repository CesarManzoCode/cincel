# .S files are preprocessed in assembler mode: `# text` lines are comments,
# '$' does not join names and lone quotes are allowed.
set -u
. "$(dirname "$0")/pp/lib.sh"
run_E "$tmp/o.i" "$pp_dir/asm.S"
has_line "$tmp/o.i" "movl \$60, %eax # it's a comment"
has_line "$tmp/o.i" 'call foo@PLT'
lacks "$tmp/o.i" 'this is a comment line'
exit 0
