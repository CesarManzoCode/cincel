#!/usr/bin/env python3
"""Diagnostics on the invalid programs (vault/CONTRACT.md, sections 6 and 7).

Compiles every .c file under a directory named invalid_* of
writing-a-c-compiler-tests with $CINCEL (default build/cincel) and prints
`INVALID total=N ok=M`. A program is ok when cincel exits with a status other
than 0, is not killed by a signal (nor by the time limit) and leaves no
executable. Writes build/verify/invalid.tsv (`test`, `status`, `detail`).

Exits 0 if all 692 programs are ok, 1 if not, 77 if a system tool is missing.
"""

import concurrent.futures
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SUITE = os.path.join(ROOT, ".cache", "src", "writing-a-c-compiler-tests", "tests")
VERIFY = os.path.join(ROOT, "build", "verify")
EXPECTED_TOTAL = 692
TIMEOUT = 60


def cincel_path():
    c = os.environ.get("CINCEL", "build/cincel")
    if os.sep in c:
        return os.path.abspath(c)
    found = shutil.which(c)
    return found if found else os.path.join(ROOT, "build", c)


def invalid_programs():
    found = []
    for dirpath, dirnames, filenames in os.walk(SUITE):
        dirnames.sort()
        rel = os.path.relpath(dirpath, SUITE)
        if not any(part.startswith("invalid_") for part in rel.split(os.sep)):
            continue
        for name in sorted(filenames):
            if name.endswith(".c"):
                found.append(os.path.join(dirpath, name))
    return sorted(found)


def check(cincel, src, workdir):
    """Returns (status, detail) for one program."""
    d = tempfile.mkdtemp(dir=workdir)
    try:
        exe = os.path.join(d, "a.out")
        try:
            p = subprocess.run([cincel, src, "-o", exe], cwd=d, stdin=subprocess.DEVNULL,
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                               timeout=TIMEOUT)
        except subprocess.TimeoutExpired:
            return "timeout", "no answer after %d s" % TIMEOUT
        first = p.stderr.decode("utf-8", "replace").strip().split("\n")[0]
        if p.returncode < 0:
            return "signal", "killed by signal %d" % -p.returncode
        if p.returncode == 0:
            return "accepted", "exit status 0"
        if os.path.lexists(exe) or os.listdir(d):
            return "output", "rejected with status %d but left %s" % (
                p.returncode, ", ".join(sorted(os.listdir(d))))
        return "ok", "status %d: %s" % (p.returncode, first.replace("\t", " "))
    finally:
        shutil.rmtree(d, ignore_errors=True)


def main():
    cincel = cincel_path()
    if not os.access(cincel, os.X_OK):
        print("invalid.py: %s is not an executable (run make first)" % cincel, file=sys.stderr)
        return 1
    for tool in ("as", "ld"):
        if shutil.which(tool) is None:
            print("invalid.py: missing tool: " + tool, file=sys.stderr)
            return 77
    if not os.path.isdir(SUITE):
        print("invalid.py: %s is missing (run make fetch)" % SUITE, file=sys.stderr)
        return 1

    programs = invalid_programs()
    os.makedirs(VERIFY, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="cincel-invalid-") as work:
        with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 1) as pool:
            results = list(pool.map(lambda s: check(cincel, s, work), programs))

    ok = 0
    with open(os.path.join(VERIFY, "invalid.tsv"), "w") as out:
        out.write("test\tstatus\tdetail\n")
        for src, (status, detail) in zip(programs, results):
            rel = os.path.relpath(src, SUITE)
            out.write("%s\t%s\t%s\n" % (rel, status, detail))
            if status == "ok":
                ok += 1
            else:
                print("NOT-OK %s: %s" % (rel, detail))

    total = len(programs)
    print("INVALID total=%d ok=%d" % (total, ok))
    if total != EXPECTED_TOTAL:
        print("invalid.py: expected %d programs, found %d" % (EXPECTED_TOTAL, total),
              file=sys.stderr)
        return 1
    return 0 if ok == total else 1


if __name__ == "__main__":
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import harnesslock  # noqa: E402
    harnesslock.hold("invalid")
    sys.exit(main())
