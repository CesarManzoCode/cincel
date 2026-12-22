#!/usr/bin/env python3
"""The additional real projects (vault/CONTRACT.md, sections 5, 6 and 7).

    python3 scripts/projects.py [NAME ...]

Each project is copied from its pristine tree in .cache/src/ to
build/projects/<name>/src/ and built there with $CINCEL, without touching
any .c or .h, only with options of configure and make:

- bzip2 1.0.8: `make CC=$CINCEL test`; passes if make exits with 0.
- libpng 1.6.59, xz 5.8.5, pcre2 10.49, libyaml 0.2.5:
  `./configure CC=$CINCEL --disable-shared && make check`; pass if make
  exits with 0 and every test-suite.log of the tree says `# FAIL:  0` and
  `# ERROR: 0` (and has at least one test).

Prints `PASS <name>` or `FAIL <name>` per project. The suite's record goes
to build/projects/<name>/test.log (bzip2: the output of `make test`; the
others: their test-suite.log files); the output of configure and make goes
to build/projects/<name>/build.log.

Exit: 0 if every project passes, 1 if not, 77 if a system tool is missing.
"""

import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CACHE = os.path.join(ROOT, ".cache", "src")
BUILD = os.path.join(ROOT, "build", "projects")

# Generous bounds: with gcc the five suites take between 4 and 34 s.
CONFIGURE_TIMEOUT = 1800
MAKE_TIMEOUT = 3 * 3600

# (name, directory in .cache/src, kind)
PROJECTS = [
    ("bzip2", "bzip2-1.0.8", "make"),
    ("libpng", "libpng-1.6.59", "autoconf"),
    ("xz", "xz-5.8.5", "autoconf"),
    ("pcre2", "pcre2-10.49", "autoconf"),
    ("libyaml", "yaml-0.2.5", "autoconf"),
]

TOOLS = ["make", "sh", "ar", "ranlib", "as", "ld", "cmp", "diff", "sed", "awk", "grep"]


def cincel_path():
    c = os.environ.get("CINCEL", os.path.join("build", "cincel"))
    if os.sep in c:
        return os.path.abspath(c)
    found = shutil.which(c)
    return found if found else os.path.join(ROOT, "build", c)


def project_env():
    env = dict(os.environ)
    # A make above this one (make verify) must not pass its variables, CC
    # among them, down to the projects' makefiles.
    for var in ("MAKEFLAGS", "MFLAGS", "MAKELEVEL"):
        env.pop(var, None)
    # Messages in English and stable sorting for the suites' scripts.
    env["LC_ALL"] = "C"
    return env


def run(argv, cwd, log, timeout, env):
    """Runs argv appending its output to log; returns its exit status (None
    on time out)."""
    with open(log, "ab") as out:
        out.write(("\n$ %s\n" % " ".join(argv)).encode())
        out.flush()
        try:
            p = subprocess.run(argv, cwd=cwd, env=env, stdin=subprocess.DEVNULL,
                               stdout=out, stderr=subprocess.STDOUT, timeout=timeout)
        except subprocess.TimeoutExpired:
            out.write(b"\n(timed out after %d s)\n" % timeout)
            return None
    return p.returncode


def jobs():
    return str(max(1, min(os.cpu_count() or 1, 16)))


def suite_logs(tree):
    """test-suite.log files of an automake tree, in a stable order."""
    found = []
    for dirpath, dirnames, filenames in os.walk(tree):
        dirnames.sort()
        if "test-suite.log" in filenames:
            found.append(os.path.join(dirpath, "test-suite.log"))
    return found


def summary_ok(text):
    total = re.search(r"(?m)^# TOTAL:\s*(\d+)\s*$", text)
    fail = re.search(r"(?m)^# FAIL:\s*(\d+)\s*$", text)
    error = re.search(r"(?m)^# ERROR:\s*(\d+)\s*$", text)
    return bool(total and fail and error and int(total.group(1)) > 0
                and int(fail.group(1)) == 0 and int(error.group(1)) == 0)


def build_make(tree, cincel, build_log, test_log, env):
    """bzip2: make CC=$CINCEL test; the output is the suite's record."""
    status = run(["make", "CC=" + cincel, "test"], tree, test_log, MAKE_TIMEOUT, env)
    with open(build_log, "w") as f:
        f.write("see test.log: `make CC=%s test` builds and tests in one step\n" % cincel)
    return status == 0


def build_autoconf(tree, cincel, build_log, test_log, env):
    status = run(["./configure", "CC=" + cincel, "--disable-shared"], tree, build_log,
                 CONFIGURE_TIMEOUT, env)
    if status != 0:
        with open(test_log, "w") as f:
            f.write("configure exited with %s; see build.log\n" % status)
        return False
    status = run(["make", "-j" + jobs(), "check"], tree, build_log, MAKE_TIMEOUT, env)
    logs = suite_logs(tree)
    ok = status == 0 and bool(logs)
    with open(test_log, "w") as out:
        if not logs:
            out.write("make check exited with %s and left no test-suite.log; see build.log\n"
                      % status)
        for path in logs:
            with open(path, errors="replace") as f:
                text = f.read()
            ok = ok and summary_ok(text)
            out.write("==> %s <==\n" % os.path.relpath(path, tree))
            out.write(text)
            if not text.endswith("\n"):
                out.write("\n")
    return ok


def main():
    names = [p[0] for p in PROJECTS]
    wanted = sys.argv[1:] or names
    unknown = [n for n in wanted if n not in names]
    if unknown:
        print("projects.py: unknown projects: " + ", ".join(unknown), file=sys.stderr)
        return 2
    missing = [t for t in TOOLS if shutil.which(t) is None]
    if missing:
        print("projects.py: missing tools: " + " ".join(missing), file=sys.stderr)
        return 77
    cincel = cincel_path()
    if not os.access(cincel, os.X_OK):
        print("projects.py: %s is not an executable (run make first)" % cincel, file=sys.stderr)
        return 1

    env = project_env()
    failed = []
    for name, srcdir, kind in PROJECTS:
        if name not in wanted:
            continue
        pristine = os.path.join(CACHE, srcdir)
        base = os.path.join(BUILD, name)
        tree = os.path.join(base, "src")
        build_log = os.path.join(base, "build.log")
        test_log = os.path.join(base, "test.log")
        shutil.rmtree(base, ignore_errors=True)
        os.makedirs(base)
        if not os.path.isdir(pristine):
            with open(test_log, "w") as f:
                f.write("%s is missing (run make fetch)\n" % pristine)
            ok = False
        else:
            # symlinks=True keeps the tree as the archive has it.
            shutil.copytree(pristine, tree, symlinks=True)
            if kind == "make":
                ok = build_make(tree, cincel, build_log, test_log, env)
            else:
                ok = build_autoconf(tree, cincel, build_log, test_log, env)
        print("%s %s" % ("PASS" if ok else "FAIL", name), flush=True)
        if not ok:
            failed.append(name)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import harnesslock  # noqa: E402
    harnesslock.hold("projects")
    sys.exit(main())
