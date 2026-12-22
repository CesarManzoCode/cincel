#!/usr/bin/env python3
"""Memory limits (vault/CONTRACT.md, sections 2.9 and 6).

    python3 scripts/memory.py [--maxrss build/verify/maxrss.tsv]

Compiles the SQLite 3.54.1 amalgamation with `$CINCEL -O2 -c` and takes
the maximum resident memory of its process tree (os.wait4); reads the
maximum that make verify recorded per step in build/verify/maxrss.tsv
(`paso`, `max_rss_kib`). Prints

    MEMORY cincel_sqlite_mib=<n> max_step_mib=<n>

Exit: 0 if cincel used at most 1024 MiB and no step used more than
14 GiB; 1 if not, or if the compilation fails or maxrss.tsv is missing.
"""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SQLITE3 = os.path.join(ROOT, ".cache", "src", "sqlite-amalgamation-3540100", "sqlite3.c")
MAXRSS = os.path.join(ROOT, "build", "verify", "maxrss.tsv")
CINCEL_LIMIT_KIB = 1024 * 1024
STEP_LIMIT_KIB = 14 * 1024 * 1024


def cincel_path():
    c = os.environ.get("CINCEL", os.path.join("build", "cincel"))
    if os.sep in c:
        return os.path.abspath(c)
    found = shutil.which(c)
    return found if found else os.path.join(ROOT, "build", c)


def read_maxrss(path):
    rows = []
    with open(path) as f:
        for line in f:
            cols = line.rstrip("\n").split("\t")
            if not line.strip() or cols == ["paso", "max_rss_kib"]:
                continue
            if len(cols) != 2 or not cols[1].strip().isdigit():
                raise ValueError("malformed row %r" % line)
            rows.append((cols[0], int(cols[1])))
    return rows


def main():
    ap = argparse.ArgumentParser(description="Memory limits of section 2.9.")
    ap.add_argument("--maxrss", default=MAXRSS)
    args = ap.parse_args()
    cincel = cincel_path()
    if not os.access(cincel, os.X_OK):
        print("memory.py: FAIL: %s is not an executable (run make first)" % cincel, file=sys.stderr)
        return 1
    if not os.path.isfile(SQLITE3):
        print("memory.py: FAIL: %s is missing (run make fetch)" % SQLITE3, file=sys.stderr)
        return 1

    with tempfile.TemporaryDirectory(prefix="cincel-memory-") as work:
        proc = subprocess.Popen([cincel, "-O2", "-c", SQLITE3, "-o", os.path.join(work, "sqlite3.o")],
                                cwd=work, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                                stderr=subprocess.PIPE)
        err = proc.stderr.read()
        _, wstatus, rusage = os.wait4(proc.pid, 0)
        proc.stderr.close()
        proc.returncode = os.waitstatus_to_exitcode(wstatus)
    if proc.returncode != 0:
        print("memory.py: FAIL: cincel -O2 -c sqlite3.c exited %s: %s"
              % (proc.returncode, err.decode("utf-8", "replace")[-300:]), file=sys.stderr)
        return 1
    sqlite_kib = rusage.ru_maxrss

    try:
        rows = read_maxrss(args.maxrss)
    except (OSError, ValueError) as e:
        print("memory.py: FAIL: %s: %s (run make verify)" % (args.maxrss, e), file=sys.stderr)
        return 1
    if not rows:
        print("memory.py: FAIL: %s has no steps" % args.maxrss, file=sys.stderr)
        return 1
    step, step_kib = max(rows, key=lambda r: r[1])

    print("MEMORY cincel_sqlite_mib=%.1f max_step_mib=%.1f" % (sqlite_kib / 1024.0, step_kib / 1024.0))
    ok = True
    if sqlite_kib > CINCEL_LIMIT_KIB:
        print("memory.py: FAIL: cincel used %d KiB on sqlite3.c, limit %d KiB"
              % (sqlite_kib, CINCEL_LIMIT_KIB), file=sys.stderr)
        ok = False
    if step_kib > STEP_LIMIT_KIB:
        print("memory.py: FAIL: step %s used %d KiB, limit %d KiB" % (step, step_kib, STEP_LIMIT_KIB),
              file=sys.stderr)
        ok = False
    return 0 if ok else 1


if __name__ == "__main__":
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import harnesslock  # noqa: E402
    harnesslock.hold("memory")
    sys.exit(main())
