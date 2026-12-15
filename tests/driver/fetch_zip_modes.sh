# scripts/fetch.py keeps the permission bits that a Unix archiver recorded
# in a zip (SQLite's configure and autosetup scripts must stay executable),
# applies no set-id bit, leaves members without recorded bits as zipfile
# extracts them, and records the change in the stamp of zip entries.
set -u
fail() { echo "fetch_zip_modes.sh: $*" >&2; exit 1; }
tests=${TESTS_DIR:-$(cd "$(dirname "$0")/.." && pwd)}
scripts="$tests/../scripts"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT

python3 -I - "$scripts" "$tmp" << 'PY' || fail "the extraction check failed"
import os, stat, sys, zipfile
scripts, tmp = sys.argv[1], sys.argv[2]
sys.path.insert(0, scripts)
import fetch

archive = os.path.join(tmp, "t.zip")
with zipfile.ZipFile(archive, "w") as zf:
    def add(name, mode, system=3, data=b"x\n"):
        info = zipfile.ZipInfo(name)
        info.create_system = system
        info.external_attr = (mode << 16) if mode is not None else 0
        zf.writestr(info, data)
    add("top/configure", 0o100775)
    add("top/plain.c", 0o100644)
    add("top/setuid", 0o104755)
    add("top/nobits", None)
    add("top/dos", 0o100755, system=0)
dest = os.path.join(tmp, "out")
os.makedirs(dest)
fetch.extract_zip(archive, dest, [])

def mode(name):
    return stat.S_IMODE(os.stat(os.path.join(dest, "top", name)).st_mode)

errors = []
if mode("configure") != 0o775:
    errors.append("configure has mode %o" % mode("configure"))
if mode("plain.c") != 0o644:
    errors.append("plain.c has mode %o" % mode("plain.c"))
if mode("setuid") & 0o7000 or mode("setuid") != 0o755:
    errors.append("setuid has mode %o" % mode("setuid"))
for name in ("nobits", "dos"):
    if mode(name) & 0o111:
        errors.append("%s became executable" % name)
entry = {"kind": "archive", "url": "https://example.org/a.zip", "sha256": "0" * 64}
if not fetch.stamp_value(entry).endswith(" modes"):
    errors.append("zip stamp lacks the modes marker")
entry["url"] = "https://example.org/a.tar.gz"
if fetch.stamp_value(entry).endswith(" modes"):
    errors.append("tar stamp has the modes marker")
for e in errors:
    print(e, file=sys.stderr)
sys.exit(1 if errors else 0)
PY
exit 0
