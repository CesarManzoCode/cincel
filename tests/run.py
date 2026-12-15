#!/usr/bin/env python3
"""Runs cincel's own tests (vault/CONTRACT.md, section 3).

- tests/c/*.c: compiled with -O0 and -O1; the program must exit 0 and, if
  tests/c/x.expected exists, print exactly its contents. If tests/c/x.flags
  exists, its words are extra options for cincel (for example -fpermissive).
- tests/err/*.c: compiled with -O0 and -O1; cincel must exit 1 and leave no
  output file.
- tests/driver/*.sh: run with `sh`, with CINCEL in the environment; must exit 0.
- tests/predef.c: compiled with -O0 and -O1; output must match
  tests/predef.expected byte for byte.

Exits 0 only if every test passes.
"""

import argparse
import os
import subprocess
import sys
import tempfile

TESTS = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(TESTS)
OPT_LEVELS = ["-O0", "-O1"]
COMPILE_TIMEOUT = 120
RUN_TIMEOUT = 30


class Runner:
    def __init__(self, cincel, workdir, verbose):
        self.cincel = cincel
        self.workdir = workdir
        self.verbose = verbose
        self.passed = 0
        self.failures = []
        self.counter = 0

    def fresh_dir(self):
        self.counter += 1
        d = os.path.join(self.workdir, str(self.counter))
        os.mkdir(d)
        return d

    def result(self, name, error):
        if error is None:
            self.passed += 1
            if self.verbose:
                print("PASS " + name)
        else:
            self.failures.append(name)
            print("FAIL %s: %s" % (name, error))

    def run(self, argv, cwd, timeout, env=None):
        try:
            p = subprocess.run(argv, cwd=cwd, env=env, stdin=subprocess.DEVNULL,
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                               timeout=timeout)
        except subprocess.TimeoutExpired:
            return None, b"", b"timed out after %d s" % timeout
        except OSError as e:
            return None, b"", str(e).encode()
        return p.returncode, p.stdout, p.stderr

    def compile_and_run(self, src, opt, expected, flags=()):
        """Returns None on success or a description of the failure."""
        d = self.fresh_dir()
        exe = os.path.join(d, "a.out")
        code, _, err = self.run([self.cincel, opt] + list(flags) + [src, "-o", exe], d,
                                COMPILE_TIMEOUT)
        if code != 0:
            return "cincel exited with %s: %s" % (describe(code), tail(err))
        code, out, err = self.run([exe], d, RUN_TIMEOUT)
        if code != 0:
            return "program exited with %s: %s" % (describe(code), tail(err))
        if expected is not None and out != expected:
            return "output differs from the expected file"
        return None

    def check_rejected(self, src, opt):
        d = self.fresh_dir()
        obj = os.path.join(d, "out.o")
        code, _, err = self.run([self.cincel, opt, "-c", src, "-o", obj], d, COMPILE_TIMEOUT)
        if code != 1:
            return "cincel exited with %s, expected 1: %s" % (describe(code), tail(err))
        if os.path.lexists(obj):
            return "rejected, but the output file exists"
        return None

    def run_driver(self, script):
        d = self.fresh_dir()
        env = dict(os.environ)
        env["CINCEL"] = self.cincel
        env["TESTS_DIR"] = TESTS
        env["TMPDIR"] = d
        code, out, err = self.run(["sh", script], d, COMPILE_TIMEOUT, env)
        if code != 0:
            return "exited with %s: %s" % (describe(code), tail(out + err))
        return None


def describe(code):
    if code is None:
        return "no status"
    if code < 0:
        return "signal %d" % -code
    return "status %d" % code


def tail(data, limit=400):
    text = data.decode("utf-8", "replace").strip()
    if len(text) > limit:
        text = "..." + text[-limit:]
    return text.replace("\n", " | ")


def sources(directory, ext):
    path = os.path.join(TESTS, directory)
    if not os.path.isdir(path):
        return []
    return [os.path.join(path, n) for n in sorted(os.listdir(path)) if n.endswith(ext)]


def read_expected(path):
    try:
        with open(path, "rb") as f:
            return f.read()
    except FileNotFoundError:
        return None


def read_flags(path):
    """Extra cincel options of a tests/c program: the words of x.flags."""
    try:
        with open(path) as f:
            return f.read().split()
    except FileNotFoundError:
        return []


def main():
    ap = argparse.ArgumentParser(description="Runs cincel's own tests.")
    ap.add_argument("--cincel", default=os.path.join(ROOT, "build", "cincel"),
                    help="compiler under test (default: build/cincel)")
    ap.add_argument("-v", "--verbose", action="store_true", help="also list passing tests")
    args = ap.parse_args()

    cincel = os.path.abspath(args.cincel)
    if not os.access(cincel, os.X_OK):
        print("run.py: %s is not an executable" % cincel, file=sys.stderr)
        return 2

    with tempfile.TemporaryDirectory(prefix="cincel-tests-") as work:
        r = Runner(cincel, work, args.verbose)

        for src in sources("c", ".c"):
            expected = read_expected(src[:-2] + ".expected")
            flags = read_flags(src[:-2] + ".flags")
            for opt in OPT_LEVELS:
                r.result("%s %s" % (os.path.relpath(src, ROOT), opt),
                         r.compile_and_run(src, opt, expected, flags))

        for src in sources("err", ".c"):
            for opt in OPT_LEVELS:
                r.result("%s %s" % (os.path.relpath(src, ROOT), opt), r.check_rejected(src, opt))

        for script in sources("driver", ".sh"):
            r.result(os.path.relpath(script, ROOT), r.run_driver(script))

        predef = os.path.join(TESTS, "predef.c")
        if os.path.isfile(predef):
            expected = read_expected(os.path.join(TESTS, "predef.expected"))
            for opt in OPT_LEVELS:
                if expected is None:
                    r.result("tests/predef.c " + opt, "tests/predef.expected is missing")
                else:
                    r.result("tests/predef.c " + opt, r.compile_and_run(predef, opt, expected))

    total = r.passed + len(r.failures)
    print("%d passed, %d failed, %d total" % (r.passed, len(r.failures), total))
    return 1 if r.failures else 0


if __name__ == "__main__":
    sys.exit(main())
