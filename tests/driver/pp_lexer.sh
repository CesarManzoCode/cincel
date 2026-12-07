# Phases 1 to 3: universal character names in identifiers, pp-numbers,
# punctuators, digraphs and literal prefixes (C11 6.4).
set -u
. "$(dirname "$0")/pp/lib.sh"
run_E "$tmp/o.i" "$pp_dir/lexer.c"
has_line "$tmp/o.i" 'coffee'
has_line "$tmp/o.i" 'x = 0x1p-3 + 1e+5 + 1.2.3e+x + 0xe+1;'
has_line "$tmp/o.i" 'a+++++b'
has_line "$tmp/o.i" '%:%: <::>'
has_line "$tmp/o.i" 's = u8"a" u"b" U"c" L"d";'
has_line "$tmp/o.i" "c = L'e' u'f' U'g';"

# u8, u and U are prefixes from C11 on; L always is.
compare_tokens prefixes.c prefixes.expected -std=c11
"$CINCEL" -E -std=c99 "$pp_dir/prefixes.c" > "$tmp/o.i" 2> "$tmp/err"
code=$?
[ "$code" -eq 1 ] || fail "pasting u and \"y\" in C99 exited with $code, expected 1"
exit 0
