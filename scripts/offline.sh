#!/bin/sh
# Verification without network (vault/CONTRACT.md, sections 2.9, 3 and 6).
#
#   sh scripts/offline.sh
#
# Runs `unshare -rn make verify` from the repository: a new user and network
# namespace without interfaces, so no step can reach the network. The cache
# (.cache/) must be full already (make fetch). CINCEL passes through.
# Exit: 0 if make verify passes, 1 if not, 77 if unshare is missing or the
# system does not allow the namespace.
set -u
HARNESS=offline.sh
OWN_CINCEL=1
. "$(dirname -- "$0")/lib.sh"

command -v unshare > /dev/null 2>&1 || { echo "$HARNESS: missing tool: unshare" >&2; exit 77; }
need make
unshare -rn true > /dev/null 2>&1 || {
    echo "$HARNESS: unshare -rn is not permitted on this system" >&2
    exit 77
}
cd "$ROOT" || exit 1
unset MAKEFLAGS MFLAGS MAKELEVEL
unshare -rn make verify
status=$?
echo "OFFLINE verify=$status"
[ "$status" -eq 0 ] || die "unshare -rn make verify exited with $status"
exit 0
