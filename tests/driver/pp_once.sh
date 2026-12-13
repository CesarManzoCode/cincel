# #pragma once and include guards: each header's text appears once.
set -u
. "$(dirname "$0")/pp/lib.sh"
check_tokens once
run_E "$tmp/o.i" "$pp_dir/once.c"
lacks "$tmp/o.i" 'pragma once'
exit 0
