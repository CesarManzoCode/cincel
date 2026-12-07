# -D and -U apply in command-line order.
set -u
. "$(dirname "$0")/pp/lib.sh"
compare_tokens defines.c defines.1.expected -DA=1 -UA -DB -DC=3 -UC -DC=4 '-DF(x)=x+1' -DG=
compare_tokens defines.c defines.2.expected -UA -DA
compare_tokens defines.c defines.2.expected -U A -D A
exit 0
