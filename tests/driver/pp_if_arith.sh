# #if arithmetic: intmax_t and uintmax_t, short-circuit, defined, ?: and
# character constants (C11 6.10.1).
set -u
. "$(dirname "$0")/pp/lib.sh"
check_tokens if_arith
check_tokens if_arith -std=c11
exit 0
