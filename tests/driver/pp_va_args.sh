# Variadic macros and __VA_ARGS__ (C11 6.10.3), including `, ## __VA_ARGS__`.
set -u
. "$(dirname "$0")/pp/lib.sh"
check_tokens va_args
run_E "$tmp/o.i" "$pp_dir/va_args.c"
has_line "$tmp/o.i" '6: "a , b,c"'
exit 0
