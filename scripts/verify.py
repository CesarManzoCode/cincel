#!/usr/bin/env python3
"""Runs every harness of scripts/ without network (vault/CONTRACT.md, section 3).

Each step's standard output and error go to build/verify/<step>.log; the
maximum resident memory of its process tree (os.wait4) goes to
build/verify/maxrss.tsv (`paso`, `max_rss_kib`). Prints one line per step
with its exit status. Exits 0 only if every step exits 0.

    python3 scripts/verify.py [--only STEP ...] [--list]

Later mini sprints add their steps to STEPS, in the order of section 6.
"""

import argparse
import os
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VERIFY = os.path.join(ROOT, "build", "verify")

# (step name, command); commands run with the repository as current directory.
STEPS = [
    ("hello", ["sh", "scripts/hello.sh"]),
    ("cc-interface", ["sh", "scripts/cc-interface.sh"]),
    ("c-testsuite", ["sh", "scripts/c-testsuite.sh"]),
    ("wacc-18", ["sh", "scripts/wacc.sh", "18", "--extra-credit"]),
    ("invalid", [sys.executable, "scripts/invalid.py"]),
    ("independence", ["sh", "scripts/independence.sh"]),
    ("torture-execute", [sys.executable, "scripts/torture.py", "execute"]),
    ("torture-compile", [sys.executable, "scripts/torture.py", "compile"]),
    ("sqlite", ["sh", "scripts/sqlite.sh"]),
    ("lua", ["sh", "scripts/lua.sh"]),
    ("zlib", ["sh", "scripts/zlib.sh"]),
    ("projects", [sys.executable, "scripts/projects.py"]),
    ("bootstrap", ["sh", "scripts/bootstrap.sh"]),
    ("stage-equiv", ["sh", "scripts/stage-equiv.sh"]),
    ("determinism", ["sh", "scripts/determinism.sh"]),
    ("sanitize", ["sh", "scripts/sanitize.sh"]),
    ("csmith", [sys.executable, "scripts/csmith.py"]),
    ("yarpgen", [sys.executable, "scripts/yarpgen.py"]),
]


def describe(status):
    if status < 0:
        return "signal %d" % -status
    if status == 77:
        return "77 (missing tool or permission)"
    return str(status)


def run_step(name, argv, env):
    """Runs one step; returns (exit status, max_rss_kib, seconds)."""
    log = os.path.join(VERIFY, name + ".log")
    open(log, "wb").close()
    # Append mode: a harness may write its own log under the same name
    # (wacc.sh writes wacc-N.log) and both writers then only append.
    fd = os.open(log, os.O_WRONLY | os.O_APPEND)
    start = time.monotonic()
    try:
        proc = subprocess.Popen(argv, cwd=ROOT, env=env, stdin=subprocess.DEVNULL,
                                stdout=fd, stderr=fd)
        _, wstatus, rusage = os.wait4(proc.pid, 0)
        proc.returncode = os.waitstatus_to_exitcode(wstatus)
    finally:
        os.close(fd)
    return proc.returncode, rusage.ru_maxrss, time.monotonic() - start


def main():
    ap = argparse.ArgumentParser(description="Runs the harnesses of make verify.")
    ap.add_argument("--only", action="append", metavar="STEP", help="run only these steps")
    ap.add_argument("--list", action="store_true", help="list the steps and exit")
    args = ap.parse_args()

    names = [n for n, _ in STEPS]
    if args.list:
        print("\n".join(names))
        return 0
    selected = STEPS
    if args.only:
        unknown = [n for n in args.only if n not in names]
        if unknown:
            print("verify.py: unknown steps: " + ", ".join(unknown), file=sys.stderr)
            return 2
        selected = [s for s in STEPS if s[0] in args.only]

    env = dict(os.environ)
    # Default build/cincel of this repository; a relative CINCEL is taken
    # from the current directory, as the harnesses do.
    cincel = env.get("CINCEL", os.path.join(ROOT, "build", "cincel"))
    if os.sep in cincel:
        env["CINCEL"] = os.path.abspath(cincel)

    os.makedirs(VERIFY, exist_ok=True)
    failed = []
    rows = []
    for name, argv in selected:
        status, maxrss, seconds = run_step(name, argv, env)
        rows.append((name, maxrss))
        verdict = "PASS" if status == 0 else "FAIL"
        print("%s %s (exit %s, %.1f s, %d KiB)" % (verdict, name, describe(status), seconds, maxrss),
              flush=True)
        if status != 0:
            failed.append(name)

    with open(os.path.join(VERIFY, "maxrss.tsv"), "w") as out:
        out.write("paso\tmax_rss_kib\n")
        for name, maxrss in rows:
            out.write("%s\t%d\n" % (name, maxrss))

    if failed:
        print("verify: %d of %d steps failed: %s" % (len(failed), len(selected), " ".join(failed)))
        return 1
    print("verify: %d steps passed" % len(selected))
    return 0


if __name__ == "__main__":
    sys.exit(main())
