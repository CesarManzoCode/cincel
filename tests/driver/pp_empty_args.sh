# # and ## with empty macro arguments: placemarkers (C11 6.10.3.3).
set -u
. "$(dirname "$0")/pp/lib.sh"
check_tokens empty_args
exit 0
