# Predefined macros per -std (vault/CONTRACT.md, section 2.2).
set -u
. "$(dirname "$0")/pp/lib.sh"
src="$pp_dir/std.c"

env -u SOURCE_DATE_EPOCH "$CINCEL" -E "$src" > "$tmp/d.i" || fail "default mode failed"
has_line "$tmp/d.i" 'version 201112L'
has_line "$tmp/d.i" 'hosted 1 stdc 1'
has_line "$tmp/d.i" 'iec559'
has_line "$tmp/d.i" 'date "Jan  1 1970" time "00:00:00"'
has_line "$tmp/d.i" 'counter 0 1'
has_line "$tmp/d.i" 'cincel 1 x86 1 order 1234 char_bit 8'
has_line "$tmp/d.i" 'sizes 4 8 8 16'
lacks "$tmp/d.i" gnuc_defined
lacks "$tmp/d.i" iec559_complex
lacks "$tmp/d.i" no_threads
lacks "$tmp/d.i" no_version

for std in c11 gnu11; do
    run_E "$tmp/o.i" -std=$std "$src"
    has_line "$tmp/o.i" 'version 201112L'
done
for std in c99 gnu99; do
    run_E "$tmp/o.i" -std=$std "$src"
    has_line "$tmp/o.i" 'version 199901L'
done
for std in c17 gnu17; do
    run_E "$tmp/o.i" -std=$std "$src"
    has_line "$tmp/o.i" 'version 201710L'
done
for std in -std=c89 -std=c90 -std=gnu89 -ansi; do
    run_E "$tmp/o.i" $std "$src"
    has_line "$tmp/o.i" 'version __STDC_VERSION__'
    has_line "$tmp/o.i" 'no_version'
done

SOURCE_DATE_EPOCH=86400 "$CINCEL" -E "$src" > "$tmp/o.i" || fail "SOURCE_DATE_EPOCH=86400 failed"
has_line "$tmp/o.i" 'date "Jan  2 1970" time "00:00:00"'
SOURCE_DATE_EPOCH=1700000000 "$CINCEL" -E "$src" > "$tmp/o.i" || fail "SOURCE_DATE_EPOCH=1700000000 failed"
has_line "$tmp/o.i" 'date "Nov 14 2023" time "22:13:20"'
exit 0
