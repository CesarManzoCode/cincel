# The macro replacement examples of C11 6.10.3.3, 6.10.3.4 and 6.10.3.5
# give the token sequences the standard shows.
set -u
. "$(dirname "$0")/pp/lib.sh"

for n in c11_ex3 c11_ex4 c11_ex5 c11_ex6 c11_ex7 c11_hash_hash c11_nested; do
    check_tokens "$n"
done

# White space inside the strings made by # (6.10.3.2p2).
run_E "$tmp/o.i" "$pp_dir/c11_hash_hash.c"
grep -Fq '"x ## y"' "$tmp/o.i" || fail 'hash_hash: no "x ## y" in the output'
run_E "$tmp/o.i" "$pp_dir/c11_ex7.c"
grep -Fq 'puts("The first, second, and third items.")' "$tmp/o.i" ||
    fail 'showlist: wrong string'
grep -Fq 'puts("x>y")' "$tmp/o.i" || fail 'report: wrong string'
run_E "$tmp/o.i" "$pp_dir/c11_ex4.c"
grep -Fq '"strncmp(\"abc\\0d\", \"abc\", '"'"'\\4'"'"') == 0"' "$tmp/o.i" ||
    fail 'str(strncmp(...)): wrong string'
grep -Fq '": @\n"' "$tmp/o.i" || fail 'str(: @\n): wrong string'
exit 0
