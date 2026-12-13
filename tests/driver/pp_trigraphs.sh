# Trigraphs are replaced in the c* modes and kept in the gnu* modes;
# digraphs work in every mode (C11 5.2.1.1 and 6.4.6).
set -u
. "$(dirname "$0")/pp/lib.sh"
compare_tokens trigraphs.c trigraphs.expected -std=c11
compare_tokens trigraphs.c trigraphs.expected -std=c99
compare_tokens no_trigraphs.c no_trigraphs.c11.expected -std=c11
compare_tokens no_trigraphs.c no_trigraphs.c11.expected -std=c89
compare_tokens no_trigraphs.c no_trigraphs.gnu.expected -std=gnu11
compare_tokens no_trigraphs.c no_trigraphs.gnu.expected
check_tokens digraphs
check_tokens digraphs -std=c11
run_E "$tmp/o.i" "$pp_dir/digraphs.c"
has_line "$tmp/o.i" 'int v<:4:> = <% 1, 2 %>;'
exit 0
