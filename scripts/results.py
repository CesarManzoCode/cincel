#!/usr/bin/env python3
"""Published results (vault/CONTRACT.md, sections 3 and 8; decision D26).

    python3 scripts/results.py [--verify DIR] [--measure FILE] [--out DIR]

Writes results/measure.json (a copy of build/measure/measure.json) and
results/suites.json (schema `cincel-suites/1`) from the raw outputs that
make verify left in build/verify/:

- c_testsuite: c-testsuite.summary (`total`, `pass`, `fail`, `skip` lines);
- torture_execute and torture_compile: counts of torture-*.tsv;
- wacc: chapter 20, `Ran N tests` and the failures plus errors of the last
  `FAILED (...)` line of wacc-20.log (0 if it says OK);
- invalid: the `INVALID total=N ok=M` line of invalid.log;
- csmith and yarpgen: counts of csmith.tsv and yarpgen.tsv;
- projects: sqlite, lua and zlib from the exit status of their steps
  (status.tsv), the other five from the `PASS <name>` lines of
  projects.log; a project without a record is `NOT RUN`;
- bootstrap: fixpoint is true if the step exited 0 and the log has a
  fixed point for gcc, clang and tcc; stage2_sha256 from bootstrap.sha256.

A raw output that is missing leaves its section with null values and makes
the script exit 1 after writing what it could; that way a failed or partial
verification is published as such and not hidden.
"""

import argparse
import json
import os
import re
import shutil
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PROJECTS = ["sqlite", "lua", "zlib", "bzip2", "libpng", "xz", "pcre2", "libyaml"]
ROOTS = ["gcc", "clang", "tcc"]

problems = []


def read(path):
    try:
        with open(path, errors="replace") as f:
            return f.read()
    except OSError:
        problems.append("missing %s" % os.path.relpath(path, ROOT))
        return None


def tsv(path, header):
    text = read(path)
    if text is None:
        return None
    rows = [line.split("\t") for line in text.splitlines() if line.strip()]
    if rows and [c.strip() for c in rows[0]] == header:
        rows = rows[1:]
    return rows


def count(rows, status):
    return None if rows is None else sum(1 for r in rows if len(r) > 1 and r[1] == status)


def c_testsuite(verify):
    text = read(os.path.join(verify, "c-testsuite.summary")) or ""
    got = {k: int(v) for k, v in re.findall(r"^(total|pass|fail|skip) (\d+)$", text, re.M)}
    return {k: got.get(k) for k in ("total", "pass", "fail", "skip")}


def torture(verify, kind, statuses):
    rows = tsv(os.path.join(verify, "torture-%s.tsv" % kind), ["test", "status", "reason", "flags"])
    out = {"total": None if rows is None else len(rows)}
    for s in statuses:
        out[s] = count(rows, s)
    return out


def wacc(verify):
    text = read(os.path.join(verify, "wacc-20.log")) or ""
    ran = re.findall(r"^Ran (\d+) tests?", text, re.M)
    failures = None
    if ran:
        failed = re.findall(r"^FAILED \(([^)]*)\)", text, re.M)
        if failed:
            failures = sum(int(n) for n in re.findall(r"(?:failures|errors)=(\d+)", failed[-1]))
        elif re.search(r"^OK\b", text, re.M):
            failures = 0
    else:
        problems.append("wacc-20.log has no `Ran N tests` line")
    return {"chapter": 20, "tests": int(ran[-1]) if ran else None, "failures": failures}


def invalid(verify):
    text = read(os.path.join(verify, "invalid.log")) or ""
    m = re.findall(r"^INVALID total=(\d+) ok=(\d+)$", text, re.M)
    if not m:
        return {"total": None, "ok": None}
    return {"total": int(m[-1][0]), "ok": int(m[-1][1])}


def differential(verify, name, header, extra):
    rows = tsv(os.path.join(verify, name + ".tsv"), header)
    out = {"seeds": None if rows is None else len(rows),
           "mismatch": count(rows, "mismatch"), "cincel_crash": count(rows, "cincel_crash")}
    out.update({k: count(rows, s) for k, s in extra})
    return out


def step_status(verify):
    rows = tsv(os.path.join(verify, "status.tsv"), ["paso", "status"]) or []
    return {r[0]: r[1].strip() for r in rows if len(r) == 2}


def projects(verify, status):
    out = {}
    for name in ("sqlite", "lua", "zlib"):
        s = status.get(name)
        out[name] = "NOT RUN" if s is None else ("PASS" if s == "0" else "FAIL")
    text = read(os.path.join(verify, "projects.log")) or ""
    seen = dict((n, v) for v, n in re.findall(r"^(PASS|FAIL) (\S+)\s*$", text, re.M))
    for name in PROJECTS[3:]:
        out[name] = seen.get(name, "NOT RUN")
    return out


def bootstrap(verify, status):
    text = read(os.path.join(verify, "bootstrap.log")) or ""
    roots = set(re.findall(r"^BOOTSTRAP root=(\w+) fixpoint=ok$", text, re.M))
    fixpoint = status.get("bootstrap") == "0" and roots >= set(ROOTS)
    sums = read(os.path.join(verify, "bootstrap.sha256")) or ""
    stage2 = {}
    for digest, path in re.findall(r"^([0-9a-f]{64})\s+\*?(\S+)$", sums, re.M):
        m = re.search(r"boot-(\w+)/s2/cincel$", path)
        if m:
            stage2[m.group(1)] = digest
    return {"fixpoint": fixpoint, "stage2_sha256": {r: stage2.get(r) for r in ROOTS}}


def write_json(path, data):
    tmp = path + ".tmp"
    with open(tmp, "w") as f:
        json.dump(data, f, indent=1)
        f.write("\n")
    os.replace(tmp, path)


def main():
    ap = argparse.ArgumentParser(description="Writes results/ from the raw outputs.")
    ap.add_argument("--verify", default=os.path.join(ROOT, "build", "verify"))
    ap.add_argument("--measure", default=os.path.join(ROOT, "build", "measure", "measure.json"))
    ap.add_argument("--out", default=os.path.join(ROOT, "results"))
    args = ap.parse_args()
    v = args.verify
    os.makedirs(args.out, exist_ok=True)

    status = step_status(v)
    suites = {
        "schema": "cincel-suites/1",
        "c_testsuite": c_testsuite(v),
        "torture_execute": torture(v, "execute", ["pass", "fail", "skip"]),
        "torture_compile": torture(v, "compile", ["pass", "fail", "crash"]),
        "wacc": wacc(v),
        "invalid": invalid(v),
        "csmith": differential(v, "csmith", ["seed", "status", "detail"],
                               [("timeouts", "timeout"), ("gcc_fail", "gcc_fail")]),
        "yarpgen": differential(v, "yarpgen", ["seed", "status", "detail", "max_rss_kib"],
                                [("oversize", "oversize"), ("timeouts", "timeout"),
                                 ("gcc_fail", "gcc_fail")]),
        "projects": projects(v, status),
        "bootstrap": bootstrap(v, status),
    }
    write_json(os.path.join(args.out, "suites.json"), suites)

    try:
        with open(args.measure) as f:
            measure = json.load(f)
        if measure.get("schema") != "cincel-measure/1":
            raise ValueError("schema is %r" % measure.get("schema"))
        shutil.copyfile(args.measure, os.path.join(args.out, "measure.json"))
    except (OSError, ValueError) as e:
        problems.append("%s: %s" % (os.path.relpath(args.measure, ROOT), e))

    print("results.py: wrote %s" % os.path.relpath(args.out, ROOT))
    for p in problems:
        print("results.py: %s" % p, file=sys.stderr)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
