# __has_include with <...>, "...", macro operands and the embedded headers.
set -u
. "$(dirname "$0")/pp/lib.sh"
check_tokens has_include
exit 0
