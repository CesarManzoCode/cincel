# -Wl,a,b and -Xlinker pass their words to ld in order (vault/CONTRACT.md,
# section 2.4): a shared library gets the soname given with -Wl,-soname,...
# or -Xlinker, and a program records it as NEEDED and runs through a
# symbolic link with that name.
set -u
fail() { echo "soname.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1
command -v readelf > /dev/null 2>&1 || { echo "soname.sh: readelf not found" >&2; exit 1; }

printf 'int lib_value(void) { return 7; }\n' > lib.c
printf 'int lib_value(void);\nint main(void) { return lib_value() != 7; }\n' > main.c

"$CINCEL" -shared -fPIC -Wl,-soname,libsoname.so.1 lib.c -o libsoname.so.1.0 ||
    fail "-Wl,-soname failed"
readelf -d libsoname.so.1.0 | grep -q 'SONAME.*\[libsoname\.so\.1\]' ||
    fail "no SONAME: $(readelf -d libsoname.so.1.0)"
ln -s libsoname.so.1.0 libsoname.so.1
ln -s libsoname.so.1.0 libsoname.so
"$CINCEL" main.c -L. -lsoname -Wl,-rpath,"$tmp" -o main || fail "linking failed"
readelf -d main | grep -q 'NEEDED.*\[libsoname\.so\.1\]' || fail "main does not need the soname"
readelf -d main | grep -q "R.*PATH.*$tmp" || fail "-Wl,-rpath was not passed"
./main || fail "./main exited with $?"

"$CINCEL" -shared -Xlinker -soname -Xlinker libother.so.2 lib.c -o libother.so ||
    fail "-Xlinker -soname failed"
readelf -d libother.so | grep -q 'SONAME.*\[libother\.so\.2\]' || fail "-Xlinker: no SONAME"

# The words reach ld in the order of the command line.
: > x.o
"$CINCEL" -### -Wl,--as-needed,-z,now x.o -Xlinker --no-as-needed -o p 2> cmd ||
    fail "-### exited with $?"
grep '^ *"ld"' cmd | grep -q '"--as-needed" "-z" "now" "x.o" "--no-as-needed"' ||
    fail "wrong ld words: $(cat cmd)"

# -rdynamic exports the program's symbols.
printf 'int exported_fn(void) { return 1; }\nint main(void) { return !exported_fn(); }\n' > r.c
"$CINCEL" -rdynamic r.c -o r || fail "-rdynamic failed"
readelf --dyn-syms r | grep -q exported_fn || fail "-rdynamic did not export exported_fn"
"$CINCEL" r.c -o r2 || fail "plain link failed"
if readelf --dyn-syms r2 | grep -q exported_fn; then fail "exported_fn exported without -rdynamic"; fi
exit 0
