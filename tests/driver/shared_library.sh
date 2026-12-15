# -shared (vault/CONTRACT.md, section 2.4): a library built by cincel, with
# crti.o and crtn.o and without crt1.o, is linked into and loaded by a
# program built by cincel, both at startup (-L/-l) and with dlopen. The
# library's constructor runs, its data is shared, and a hidden symbol stays
# out of its dynamic symbol table.
set -u
fail() { echo "shared_library.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1

cat > lib.c <<'SRC'
int lib_counter = 40;
static int ready;
__attribute__((constructor)) static void init(void) { ready = 1; }
__attribute__((visibility("hidden"))) int lib_hidden(int x) { return x * 2; }
int lib_ready(void) { return ready; }
int lib_twice(int x) { return lib_hidden(x); }
int lib_bump(void) { return ++lib_counter; }
const char *lib_name(void) { return "cincel library"; }
SRC

cat > main.c <<'SRC'
#include <stdio.h>
#include <string.h>
extern int lib_counter;
int lib_ready(void);
int lib_twice(int);
int lib_bump(void);
const char *lib_name(void);
int main(void)
{
    if (!lib_ready()) return 1;
    if (lib_twice(21) != 42) return 2;
    if (lib_bump() != 41 || lib_counter != 41) return 3;
    lib_counter = 100;
    if (lib_bump() != 101) return 4;
    if (strcmp(lib_name(), "cincel library") != 0) return 5;
    puts("shared ok");
    return 0;
}
SRC

cat > dl.c <<'SRC'
#include <dlfcn.h>
#include <stdio.h>
int main(int argc, char **argv)
{
    void *h = dlopen(argv[1], RTLD_NOW);
    if (!h) { fprintf(stderr, "%s\n", dlerror()); return 1; }
    int (*twice)(int) = (int (*)(int))dlsym(h, "lib_twice");
    int (*ready)(void) = (int (*)(void))dlsym(h, "lib_ready");
    if (!twice || !ready) return 2;
    if (dlsym(h, "lib_hidden") != NULL) return 3;
    if (!ready() || twice(5) != 10) return 4;
    puts("dlopen ok");
    return dlclose(h) != 0;
}
SRC

# The link command: -shared, crti.o and crtn.o, no crt1.o, no loader.
: > lib.o
"$CINCEL" -### -shared lib.o -o libx.so 2> cmd || fail "-### -shared exited with $?"
line=$(grep '^ *"ld"' cmd) || fail "no ld command in: $(cat cmd)"
printf '%s\n' "$line" | grep -q '"-shared"' || fail "ld without -shared: $line"
printf '%s\n' "$line" | grep -q '/crti\.o"' || fail "no crti.o: $line"
printf '%s\n' "$line" | grep -q '/crtn\.o"' || fail "no crtn.o: $line"
if printf '%s\n' "$line" | grep -Eq 'crt1\.o|--dynamic-linker'; then
    fail "-shared links a startup file or a loader: $line"
fi

"$CINCEL" -shared -fPIC lib.c -o libcincelt.so 2> err || fail "-shared failed: $(cat err)"
[ -f libcincelt.so ] || fail "no library written"
"$CINCEL" main.c -L. -lcincelt -o main 2> err || fail "linking against it failed: $(cat err)"
out=$(LD_LIBRARY_PATH=. ./main) || fail "./main exited with $?"
[ "$out" = "shared ok" ] || fail "./main printed '$out'"

# The same from objects, and with the library named on the command line.
"$CINCEL" -c -fPIC lib.c -o lib.o || fail "-c lib.c failed"
"$CINCEL" -shared lib.o -o libobj.so || fail "-shared from an object failed"
"$CINCEL" main.c ./libobj.so -o main2 || fail "linking with a .so input failed"
out=$(./main2) || fail "./main2 exited with $?"
[ "$out" = "shared ok" ] || fail "./main2 printed '$out'"

"$CINCEL" dl.c -o dl || fail "linking dl.c failed"
out=$(./dl "$tmp/libcincelt.so") || fail "./dl exited with $?"
[ "$out" = "dlopen ok" ] || fail "./dl printed '$out'"

# -pie executables use the library too.
"$CINCEL" -pie main.c -L. -lcincelt -o main3 || fail "-pie link failed"
out=$(LD_LIBRARY_PATH=. ./main3) || fail "./main3 exited with $?"
[ "$out" = "shared ok" ] || fail "./main3 printed '$out'"
exit 0
