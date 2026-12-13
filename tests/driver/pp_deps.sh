# Make-style dependencies: -M, -MM, -MD, -MMD, -MF, -MT, -MQ and -MP.
set -u
. "$(dirname "$0")/pp/lib.sh"
cd "$pp_dir" || exit 1

# The words of a rule, without line continuations.
words() { tr '\\\n' '  ' < "$1" | tr -s ' '; }
has_word() { words "$1" | tr ' ' '\n' | grep -Fxq -- "$2" || fail "no '$2' in: $(cat "$1")"; }
no_word() {
    if words "$1" | tr ' ' '\n' | grep -Fxq -- "$2"; then
        fail "unexpected '$2' in: $(cat "$1")"
    fi
}

"$CINCEL" -M deps.c > "$tmp/m" 2> "$tmp/err" || fail "-M failed: $(cat "$tmp/err")"
head -n 1 "$tmp/m" | grep -q '^deps\.o: deps\.c' || fail "-M: wrong rule: $(cat "$tmp/m")"
for w in deps.c dep1.h dep2.h /usr/include/limits.h; do has_word "$tmp/m" "$w"; done
lacks "$tmp/m" 'stddef.h'
lacks "$tmp/m" 'deps_main'

"$CINCEL" -MM deps.c > "$tmp/mm" 2> "$tmp/err" || fail "-MM failed: $(cat "$tmp/err")"
for w in deps.o: deps.c dep1.h dep2.h; do has_word "$tmp/mm" "$w"; done
lacks "$tmp/mm" '/usr/include'

"$CINCEL" -MM -MT foo -MT bar deps.c > "$tmp/mt" || fail "-MT failed"
head -n 1 "$tmp/mt" | grep -q '^foo bar: deps\.c' || fail "-MT: wrong rule: $(cat "$tmp/mt")"

"$CINCEL" -MM -MQ 'a$b' deps.c > "$tmp/mq" || fail "-MQ failed"
head -n 1 "$tmp/mq" | grep -Fq 'a$$b: deps.c' || fail "-MQ: wrong rule: $(cat "$tmp/mq")"

"$CINCEL" -MM -MP deps.c > "$tmp/mp" || fail "-MP failed"
grep -Fxq 'dep1.h:' "$tmp/mp" || fail "-MP: no phony target for dep1.h: $(cat "$tmp/mp")"
grep -Fxq 'dep2.h:' "$tmp/mp" || fail "-MP: no phony target for dep2.h: $(cat "$tmp/mp")"
if grep -Fxq 'deps.c:' "$tmp/mp"; then fail "-MP: phony target for the main file"; fi

"$CINCEL" -MM -MF "$tmp/x.d" deps.c > "$tmp/stdout" || fail "-MF failed"
[ -s "$tmp/stdout" ] && fail "-MM -MF wrote to standard output"
has_word "$tmp/x.d" dep2.h

"$CINCEL" -E -MD deps.c -o "$tmp/out.i" || fail "-E -MD failed"
grep -q 'deps_main' "$tmp/out.i" || fail "-E -MD: no preprocessed text"
[ -f "$tmp/out.d" ] || fail "-E -MD -o out.i did not write out.d"
has_word "$tmp/out.d" /usr/include/limits.h
has_word "$tmp/out.d" dep1.h

"$CINCEL" -E -MMD -MF "$tmp/y.d" deps.c > "$tmp/y.i" || fail "-E -MMD failed"
grep -q 'deps_main' "$tmp/y.i" || fail "-E -MMD: no preprocessed text"
has_word "$tmp/y.d" dep1.h
lacks "$tmp/y.d" '/usr/include'
exit 0
