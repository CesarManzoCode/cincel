# -### prints the ld command without running it, in the order of
# vault/CONTRACT.md, section 2.3: --dynamic-linker, crt1.o, crti.o, the
# objects, -lc, crtn.o.
set -u
fail() { echo "link_order.sh: $*" >&2; exit 1; }
: "${CINCEL:?CINCEL must name the compiler under test}"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cd "$tmp" || exit 1

: > input.o
"$CINCEL" -### input.o -o prog > out 2> err || fail "-### exited with $?"
[ -e prog ] && fail "-### created the output"
line=$(grep '^ *"ld"' err) || fail "no ld command in: $(cat err)"
# One word per line, quotes removed.
printf '%s\n' "$line" | tr ' ' '\n' | sed -e 's/^"//' -e 's/"$//' -e '/^$/d' > words

pos() { grep -n -e "$1" words | head -n 1 | cut -d: -f1; }
p_m=$(pos '^-m$'); p_emul=$(pos '^elf_x86_64$')
p_dl=$(pos '^--dynamic-linker$'); p_ldso=$(pos '^/lib64/ld-linux-x86-64\.so\.2$')
p_crt1=$(pos '/crt1\.o$'); p_crti=$(pos '/crti\.o$')
p_obj=$(pos '^input\.o$'); p_lc=$(pos '^-lc$'); p_crtn=$(pos '/crtn\.o$')
for v in "$p_m" "$p_emul" "$p_dl" "$p_ldso" "$p_crt1" "$p_crti" "$p_obj" "$p_lc" "$p_crtn"; do
    [ -n "$v" ] || fail "missing word in ld command: $line"
done
[ "$p_emul" -eq $((p_m + 1)) ] || fail "-m is not followed by elf_x86_64"
[ "$p_ldso" -eq $((p_dl + 1)) ] || fail "--dynamic-linker is not followed by the loader"
[ "$p_dl" -lt "$p_crt1" ] && [ "$p_crt1" -lt "$p_crti" ] && [ "$p_crti" -lt "$p_obj" ] &&
    [ "$p_obj" -lt "$p_lc" ] && [ "$p_lc" -lt "$p_crtn" ] || fail "wrong order: $line"
if grep -Eq 'crtbegin|crtend|libgcc|-lgcc' words; then fail "uses gcc runtime files: $line"; fi

# -pie switches to Scrt1.o.
"$CINCEL" -### -pie input.o -o prog 2> err || fail "-### -pie exited with $?"
grep '^ *"ld"' err | grep -q '/Scrt1\.o"' || fail "-pie does not use Scrt1.o"
exit 0
